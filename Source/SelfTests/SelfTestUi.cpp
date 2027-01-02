#include "HostTestAccess.h"
#include "../ExactValue.h"
#include <JuceHeader.h>
#include "../MainComponent.h"
#include "../UpicButtonIcons.h"
#include "../CardLayoutEngine.h"
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "SelfTestPageAccess.h"
#include "../AllocCounter.h"
#include "TestWindow.h"

std::unique_ptr<juce::Component> upic::makeTestWindow (bool pluginMode)
{
    return std::make_unique<MainComponent> (pluginMode);
}

juce::String upic::testWindowGroupCaption (const juce::String& key)
{
    return MainComponent::groupCaption (key);
}

void upic::disableSelfTestRecovery()
{
    MainComponent::setRecoveryAllowed (false);
}

//==============================================================================
// The interface: the drawing, the editors, the arc list, the toolbar, the
// PM arc, the widgets and the envelope points.

void upic::runDrawingChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 6a-12. v1.33.4 (L12): drawing on a micro-time page. The review:
    //     "the stroke sampler and the quantiser dedup enforce a 15 ms
    //     minimum point spacing, so a 5 ms page keeps one point and the
    //     arc is dropped".
    {
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByNameL12 =
            [&findByNameL12](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByNameL12(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };

        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        // the shortest page the app allows: 5 ms
        mc.loadFromVar (juce::JSON::parse ("{\"pages\":[{\"duration\":0.005,\"arcs\":[]}]}"));

        auto* sc = dynamic_cast<ScoreEditor*> (findByNameL12 (mc, "score"));
        check (sc != nullptr, "the canvas is there for the micro-time test");
        if (sc != nullptr)
        {
            sc->setTool (ScoreEditor::Draw);
            const auto b = sc->getLocalBounds().toFloat();
            // the stroke stays above the pitch-centre line (that band is
            // the playhead's scrub target)
            const auto p0 = juce::Point<float> (b.getX() + b.getWidth() * 0.25f,
                                                b.getY() + b.getHeight() * 0.22f);
            const auto p1 = juce::Point<float> (b.getX() + b.getWidth() * 0.60f,
                                                b.getY() + b.getHeight() * 0.30f);
            const auto now = juce::Time::getCurrentTime();
            const auto src = juce::Desktop::getInstance().getMainMouseSource();
            juce::MouseEvent down (src, p0, juce::ModifierKeys(), 1.0f,
                                   0.0f, 0.0f, 0.0f, 0.0f, sc, sc, now, p0, now, 1, false);
            sc->mouseDown (down);
            juce::MouseEvent drag (src, p1, juce::ModifierKeys(), 1.0f,
                                   0.0f, 0.0f, 0.0f, 0.0f, sc, sc, now, p0, now, 1, true);
            sc->mouseDrag (drag);
            sc->mouseUp (drag);

            const auto piece = mc.pieceToVar();
            auto* pages = piece.getProperty ("pages", juce::var()).getArray();
            auto* arcs = pages != nullptr && pages->size() > 0
                            ? pages->getReference (0).getProperty ("arcs", juce::var()).getArray()
                            : nullptr;
            check (arcs != nullptr && arcs->size() == 1,
                   "a stroke on a 5 ms page still makes an arc",
                   arcs != nullptr ? juce::String (arcs->size()) : juce::String ("no arcs"));
            if (arcs != nullptr && arcs->size() == 1)
            {
                auto* pts = arcs->getReference (0).getProperty ("points", juce::var()).getArray();
                check (pts != nullptr && pts->size() >= 2,
                       "the micro-time arc keeps its points",
                       pts != nullptr ? juce::String (pts->size()) : juce::String ("none"));
                if (pts != nullptr && pts->size() >= 2)
                {
                    const double t0 = (double) pts->getReference (0).getProperty ("t", 0.0);
                    const double t1 = (double) pts->getReference (pts->size() - 1)
                                            .getProperty ("t", 0.0);
                    check (t1 > t0, "the points of the micro-time arc are spread out",
                           juce::String (t0, 5) + " .. " + juce::String (t1, 5));
                }
            }
        }
    }

}

void upic::runEditorChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 17. ScoreEditor interactions (in-process, no window): selection,
    //     shortcuts, arrow nudge, sieve-aware steps, zones, time-strip scrub
    {
        auto waves = upic::defaultWaveforms();
        double ph = 0.0;
        juce::CriticalSection lock;
        upic::Page pg;
        pg.durationSec = 10.0;
        for (int i = 0; i < 3; ++i)
        {
            upic::Arc a; a.id = i + 1;
            a.points = { { 1.0 + i, 220.0 * (i + 1) }, { 3.0 + i, 440.0 * (i + 1) } };
            pg.arcs.push_back(a);
        }
        ScoreEditor ed;
        ed.setModelLock(&lock);
        ed.bind(&pg, &waves, &ph, nullptr);
        ed.setSize(1000, 400);

        // v1.33.2: the global sieve cannot become empty (the checkbox is
        // the off switch); an empty list keeps the last valid set.
        ed.setSieve (true, 12, { 0 });
        ed.setSieve (true, 12, {});
        check (ed.getSieveR() == std::vector<int>({ 0 }),
               "setSieve(empty) keeps the last remainders");
        ed.setSieve (false, 12, { 0 });

        ed.keyPressed(juce::KeyPress('A', juce::ModifierKeys::commandModifier, 0));
        check(ed.getSelectedArcs().size() == 3, "ctrl+A selects all arcs",
              juce::String((int) ed.getSelectedArcs().size()));

        const double t0 = pg.arcs[0].points[0].t;
        ed.keyPressed(juce::KeyPress(juce::KeyPress::rightKey, juce::ModifierKeys(), 0));
        check(std::abs(pg.arcs[0].points[0].t - (t0 + 0.02)) < 1e-9,
              "right arrow nudges selection +0.02s", juce::String(pg.arcs[0].points[0].t, 4));

        ed.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey, juce::ModifierKeys(), 0));
        check(pg.arcs.empty(), "Del deletes the whole selection");

        upic::Arc one; one.id = pg.nextArcId++;
        one.points = { { 2.0, 300.0 }, { 5.0, 600.0 } };
        pg.arcs.push_back(one);
        ed.selectAll();
        ed.keyPressed(juce::KeyPress('D', juce::ModifierKeys::commandModifier, 0));
        check(pg.arcs.size() == 2, "ctrl+D duplicates", juce::String((int) pg.arcs.size()));
        check(pg.arcs.size() == 2 && pg.arcs[1].id != pg.arcs[0].id, "duplicate gets a fresh id");
        check(pg.arcs.size() == 2
              && std::abs(pg.arcs[1].points[0].t - pg.arcs[0].points[0].t) > 0.05,
              "duplicate is time-offset");

        // sieve-aware up/down: A440 with sieve {9} (A's only) -> A5 -> back
        upic::Page ap; ap.durationSec = 10.0;
        upic::Arc a1; a1.id = 1; a1.points = { { 1.0, 440.0 }, { 3.0, 440.0 } };
        ap.arcs.push_back(a1);
        ed.bind(&ap, &waves, &ph, nullptr);
        ed.setSieve(true, 12, { 9 });
        ed.setStickiness(1.0);
        ed.setTimeGrid(0.0);
        ed.setSelectedArc(1);
        ed.keyPressed(juce::KeyPress(juce::KeyPress::upKey, juce::ModifierKeys(), 0));
        check(std::abs(ap.arcs[0].points[0].freq - 880.0) < 0.5,
              "sieve up-arrow -> next allowed pitch A5",
              juce::String(ap.arcs[0].points[0].freq, 1));
        ed.keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys(), 0));
        check(std::abs(ap.arcs[0].points[0].freq - 440.0) < 0.5,
              "sieve down-arrow -> back to A4",
              juce::String(ap.arcs[0].points[0].freq, 1));

        // zone-aware quantization through the editor
        upic::Page zp; zp.durationSec = 10.0;
        ed.bind(&zp, &waves, &ph, nullptr);
        ed.setSieve(true, 12, { 0, 7 }); // global: C/G only
        double tSec = 1.0, f = 450.0;
        ed.quantizeXY(tSec, f);
        check(std::abs(f - 392.0) < 0.6, "editor global sieve 450 -> 392",
              juce::String(f, 2));

        const int zid = ed.addZone(4.0, 6.0, 300.0, 600.0);
        check(zid > 0 && zp.zones.size() == 1, "editor addZone inserts a zone");
        zp.zones[0].m = 12;
        zp.zones[0].remainders = { 0,1,2,3,4,5,6,7,8,9,10,11 }; // chromatic zone
        tSec = 5.0; f = 450.0;
        ed.quantizeXY(tSec, f);
        check(std::abs(f - 440.0) < 0.5, "editor zone sieve overrides global",
              juce::String(f, 2));
        tSec = 1.0; f = 450.0;
        ed.quantizeXY(tSec, f);
        check(std::abs(f - 392.0) < 0.6, "editor outside zone keeps global sieve",
              juce::String(f, 2));

        ed.setTimeGrid(4.0);
        tSec = 5.13; f = 500.0; // inside zone (zone grid = 0 -> no time snap)
        ed.quantizeXY(tSec, f);
        check(std::abs(tSec - 5.13) < 1e-9, "editor zone timeGrid 0 overrides global grid");
        tSec = 2.13; f = 500.0; // outside -> global grid snaps
        ed.quantizeXY(tSec, f);
        check(std::abs(tSec - 2.25) < 1e-9, "editor outside zone global grid snaps 2.13 -> 2.25",
              juce::String(tSec, 4));

        ed.deleteZone(zid);
        check(zp.zones.empty(), "editor deleteZone removes");

        // time-strip scrub moves the playhead
        ed.scrubTo(ed.timeToX(7.0));
        check(std::abs(ph - 7.0) < 1e-6, "centre line scrub sets playhead",
              juce::String(ph, 3));

        // v1.25: the playhead triangle at the top is a drag handle
        const auto phHandle = ed.playheadHandleRect();
        check(phHandle.getWidth() >= 20.0f && phHandle.getHeight() >= 14.0f
              && std::abs(phHandle.getCentreX() - ed.timeToX(7.0)) < 0.01f,
              "playhead triangle handle sits on the playhead",
              phHandle.toString());

        // v1.19: the scrub line runs across the middle of the canvas, so
        // the target is a narrow band at its TOP - a drawing stroke that
        // starts in the middle must not move the playhead.
        {
            const auto strip = ed.timeStripBounds();
            const auto target = ed.scrubTargetRect();
            check(target.getHeight() <= 6.0f,
                  "the scrub target is a narrow band",
                  juce::String(target.getHeight(), 1) + " dp");
            check(strip.contains(target),
                  "the scrub target stays inside the scrub line");
            check(! target.contains(strip.getCentre()),
                  "the middle of the scrub line is free for drawing");
        }
    }

}

void upic::runPanelChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 21. v1.21 (wave 19): the arc list - the inventory of the arcs, with
    //     the per-arc controls (the Rev box and the mode dropdown)
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        const juce::String json =
            "{\"pages\":["
            "{\"duration\":4,\"nextArcId\":9,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":1,\"envelopeId\":1,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":880}]}]},"
            "{\"duration\":4,\"nextArcId\":9,\"arcs\":["
            "{\"id\":2,\"mode\":2,\"refFreq\":220,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":3,\"f\":440}]},"
            "{\"id\":3,\"mode\":2,\"refFreq\":330,\"intensity\":0.7,"
            "\"points\":[{\"t\":0,\"f\":330},{\"t\":1,\"f\":660}]}]},"
            "{\"duration\":4,\"nextArcId\":9,\"arcs\":["
            "{\"id\":4,\"mode\":3,\"pmRatio\":3.5,\"pmIndex\":4.5,\"pmIndexEnv\":1,"
            "\"pmFeedback\":0.2,\"pmOps\":4,\"intensity\":0.6,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":1,\"f\":220}]}]}]}";
        mc.loadFromVar(juce::JSON::parse(json));

        // open the panel
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* ab = dynamic_cast<juce::TextButton*>(findByName(mc, "arcListBtn"));
        check(ab != nullptr, "the arc list toggle is present");
        if (ab != nullptr)
        {
            ab->setToggleState(true, juce::dontSendNotification);
            ab->onClick();
        }
        // the panel is a child of the component
        bool found = false;
        for (int i = 0; i < mc.getNumChildComponents() && ! found; ++i)
            found = dynamic_cast<ArcListPanel*>(mc.getChildComponent(i)) != nullptr;
        check(found, "the arc list panel is in the component");

        // a snapshot of the panel (for eyeballing)
        {
            ArcListPanel* panel = nullptr;
            for (int i = 0; i < mc.getNumChildComponents() && panel == nullptr; ++i)
                panel = dynamic_cast<ArcListPanel*>(mc.getChildComponent(i));
            if (panel != nullptr)
            {
                mc.timerCallback();          // build the rows
                const juce::File png = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                           .getChildFile("upic_snapshot_arclist.png");
                juce::Image hi = panel->createComponentSnapshot (panel->getLocalBounds(), false);
                if (hi.isValid())
                {
                    if (auto os = png.createOutputStream())
                    {
                        juce::PNGImageFormat fmt;
                        fmt.writeImageToStream (hi, *os);
                        os->flush();
                    }
                }
                // and the whole window with the panel open
                {
                    const juce::File png2 = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                                .getChildFile("upic_snapshot_arclist_window.png");
                    mc.setSize (1280, 800);
                    mc.resized();
                    juce::Image hi2 = mc.createComponentSnapshot (mc.getLocalBounds(), false);
                    if (hi2.isValid())
                        if (auto os = png2.createOutputStream())
                        {
                            juce::PNGImageFormat fmt;
                            fmt.writeImageToStream (hi2, *os);
                            os->flush();
                        }
                }
            }
        }

        // v1.26: the arc list selects across layers and supports a
        // Ctrl/Cmd multi-selection. Selecting a PM arc loads its PM
        // controls; PM rows no longer show the sample/live mode menu.
        {
            ArcListPanel* panel = nullptr;
            for (int i = 0; i < mc.getNumChildComponents() && panel == nullptr; ++i)
                panel = dynamic_cast<ArcListPanel*>(mc.getChildComponent(i));
            auto* sc = dynamic_cast<ScoreEditor*>(findByName(mc, "score"));
            check(panel != nullptr && sc != nullptr, "arc list selection test setup");
            if (panel != nullptr && sc != nullptr)
            {
                mc.timerCallback();
                bool pmRow = false, pmMode = true;
                for (const auto& r : panel->getRows())
                    if (r.kind == ArcListPanel::Row::arc && r.arcId == 4)
                    { pmRow = true; pmMode = r.showMode; }
                check(pmRow && ! pmMode, "PM arcs have no sample/live mode menu");

                panel->onArcClicked(2, 1, false);
                check(sc->getLayer() == 2, "arc list selection switches the canvas layer");
                check(sc->getSelectedArc() == 2, "arc list selection selects the arc");
                auto* liveTab = dynamic_cast<juce::Button*>(findByName(mc, "Live"));
                check(liveTab != nullptr && liveTab->getToggleState(),
                      "arc list selection checks the Live tab");

                panel->onArcClicked(3, 1, true);
                check(sc->getSelectedArcs().size() == 2
                      && panel->getSelectedArcs().size() == 2,
                      "arc list ctrl-click multi-selects");

                panel->onArcClicked(4, 2, false);
                auto* pr = dynamic_cast<juce::Slider*>(findByName(mc, "pmRatioSlider"));
                auto* pi = dynamic_cast<juce::Slider*>(findByName(mc, "pmIndexSlider"));
                check(pr != nullptr && pi != nullptr
                      && std::abs(pr->getValue() - 3.5) < 1e-6
                      && std::abs(pi->getValue() - 4.5) < 1e-6,
                      "arc list selection loads the PM ratio/index",
                      pr != nullptr && pi != nullptr
                          ? juce::String(pr->getValue()) + "/" + juce::String(pi->getValue())
                          : juce::String("missing"));
                auto* pmTab = dynamic_cast<juce::Button*>(findByName(mc, "PM"));
                check(pmTab != nullptr && pmTab->getToggleState(),
                      "arc list selection checks the PM tab");
            }
        }
    }

    // 21a-2. U9h-b: the arc list groups the fifth material. U9h-a put the bank
    // on the strip; the list's own table still stopped at PM, so a bank arc was
    // drawn, sounded, and appeared nowhere among the arcs it belongs with.
    {
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };

        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        mc.loadFromVar(juce::JSON::parse(
            "{\"pages\":[{\"duration\":4,\"nextArcId\":6,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"points\":[{\"t\":0,\"f\":220},{\"t\":1,\"f\":220}]},"
            "{\"id\":2,\"mode\":1,\"points\":[{\"t\":0,\"f\":330},{\"t\":1,\"f\":330}]},"
            "{\"id\":3,\"mode\":2,\"points\":[{\"t\":0,\"f\":440},{\"t\":1,\"f\":440}]},"
            "{\"id\":4,\"mode\":3,\"points\":[{\"t\":0,\"f\":550},{\"t\":1,\"f\":550}]},"
            "{\"id\":5,\"mode\":5,\"addCount\":4,"
            "\"points\":[{\"t\":0,\"f\":660},{\"t\":1,\"f\":660}]}]}]}"));

        ArcListPanel* panel = nullptr;
        for (int i = 0; i < mc.getNumChildComponents() && panel == nullptr; ++i)
            panel = dynamic_cast<ArcListPanel*>(mc.getChildComponent(i));
        auto* listBtn = dynamic_cast<juce::TextButton*>(findByName(mc, "arcListBtn"));
        check(panel != nullptr && listBtn != nullptr,
              "U9h-b the arc list is reachable for the bank");
        if (panel != nullptr && listBtn != nullptr)
        {
            listBtn->setToggleState(true, juce::dontSendNotification);
            listBtn->onClick();
            mc.timerCallback();               // the list is built on the tick

            const auto& rows = panel->getRows();
            int headAt = -1, under = 0;
            for (int i = 0; i < (int) rows.size(); ++i)
            {
                if (rows[(size_t) i].kind != ArcListPanel::Row::group) continue;
                if (! rows[(size_t) i].title.startsWith("BANK")) continue;
                headAt = i;
                for (int j = i + 1; j < (int) rows.size()
                     && rows[(size_t) j].kind == ArcListPanel::Row::arc; ++j)
                    ++under;
            }
            const bool firstIsBankArc = headAt >= 0 && under == 1
                && rows[(size_t) (headAt + 1)].arcId == 5;
            check(firstIsBankArc,
                  "U9h-b the arc list gives a bank arc its own group head",
                  headAt < 0 ? juce::String("no BANK head")
                             : rows[(size_t) headAt].title + ", "
                                 + juce::String(under) + " row(s) under it");

            // Every material the canvas can hold gets a head, and the heads run
            // in the strip's order: the list read as a column is the row read
            // left to right. The set and its names are both read from the edge,
            // so this row cannot pass by agreeing with a copy of itself - a
            // material added to either side shows up as a pair that disagreed.
            const auto& canvasModes = upic::material_inspector::canvasModes();
            juce::Array<juce::String> wanted, got;
            for (const int m : canvasModes)
                wanted.add(juce::String(upic::material_inspector::describe(m).name).toUpperCase());
            for (const auto& r : rows)
                if (r.kind == ArcListPanel::Row::group)
                    got.add(r.title.upToFirstOccurrenceOf(" ", false, false));
            juce::String gotText, wantText;
            for (const auto& n : got)   gotText  << "/" << n;
            for (const auto& n : wanted) wantText << "/" << n;
            check(got == wanted,
                  "U9h-b the arc list's heads are the materials the canvas can hold, in the strip's order",
                  gotText.substring(1) + " vs " + wantText.substring(1));

            // The palette is keyed by mode, so the failure this row watches for is a
            // material the edge gained and the palette was never asked about: its head
            // would arrive wearing the row's own fallback colour. The fallback is read
            // from a fresh Row rather than written down here, so this row cannot drift
            // from the panel the way a duplicated literal did.
            const juce::Colour fallback = ArcListPanel::Row().colour;
            juce::Array<juce::Colour> seen;
            juce::String unregistered, shared;
            int heads = 0;
            for (const auto& r : rows)
            {
                if (r.kind != ArcListPanel::Row::group) continue;
                ++heads;
                const juce::String word = r.title.upToFirstOccurrenceOf(" ", false, false);
                if (r.colour == fallback) unregistered << "/" << word;
                for (const auto& c : seen)
                    if (c == r.colour) shared << "/" << word;
                seen.add(r.colour);
            }
            check(heads == (int) canvasModes.size()
                      && unregistered.isEmpty() && shared.isEmpty(),
                  "U9h-e every material the arc list heads has a colour of its own",
                  juce::String(heads) + " head(s)"
                      + (unregistered.isEmpty() ? juce::String() : ", fallback " + unregistered.substring(1))
                      + (shared.isEmpty() ? juce::String() : ", shared " + shared.substring(1)));

            // A bank row carries neither the sample/live menu nor the direction
            // badge: the first would offer to turn the bank into another
            // material, the second belongs to a microphone or a tape.
            bool bankRow = false, bankMenu = false, bankReverse = false;
            for (const auto& r : rows)
                if (r.kind == ArcListPanel::Row::arc && r.arcId == 5)
                { bankRow = true; bankMenu = r.showMode; bankReverse = r.showReverse; }
            check(bankRow && !bankMenu && !bankReverse,
                  "U9h-b a bank arc has no sample/live mode menu",
                  bankRow ? juce::String(bankMenu ? "menu shown" : "no menu")
                            + ", " + juce::String(bankReverse ? "reversed badge" : "no badge")
                          : juce::String("no bank row"));
        }
    }

    // 21b. v1.26: the toolbar is a live editor for the selected arcs.
    // Wave / intensity changes apply immediately, Ref retunes the selected
    // arc, and the Ref control is also present on the Live tab.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        const juce::String json =
            "{\"pages\":[{\"duration\":4,\"nextArcId\":9,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":880}]},"
            "{\"id\":2,\"mode\":1,\"sampleId\":1,\"refFreq\":220,\"intensity\":0.7,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]},"
            "{\"id\":3,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":330},{\"t\":2,\"f\":660}]},"
            "{\"id\":4,\"mode\":1,\"sampleId\":1,\"refFreq\":220,\"intensity\":0.7,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]}]}]}";
        mc.loadFromVar(juce::JSON::parse(json));

        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* sc = dynamic_cast<ScoreEditor*>(findByName(mc, "score"));
        auto* wave = dynamic_cast<juce::ComboBox*>(findByName(mc, "waveBox"));
        auto* inten = dynamic_cast<juce::Slider*>(findByName(mc, "intenSlider"));
        auto* ref = dynamic_cast<juce::Slider*>(findByName(mc, "refSlider"));
        auto* sample = dynamic_cast<juce::ComboBox*>(findByName(mc, "sampleBox"));
        check(sc != nullptr && wave != nullptr && inten != nullptr && ref != nullptr
              && sample != nullptr,
              "toolbar live-edit test setup");
        if (sc != nullptr && wave != nullptr && inten != nullptr && ref != nullptr
            && sample != nullptr)
        {
            auto clickTab = [&](const char* n)
            {
                if (auto* tabButton = dynamic_cast<juce::Button*>(findByName(mc, n)))
                {
                    tabButton->setToggleState(true, juce::dontSendNotification);
                    tabButton->onClick();
                }
            };
            clickTab("Osc");
            sc->setSelectedArcs({1, 3});
            check(sc->getLayer() == 0 && sc->getSelectedArcs().size() == 2,
                  "toolbar live-edit setup selects the osc arcs",
                  "layer " + juce::String(sc->getLayer()) + " sel "
                      + juce::String((int) sc->getSelectedArcs().size()));
            wave->setSelectedId(3, juce::sendNotificationSync); // waveform id 2
            inten->setValue(0.5, juce::sendNotificationSync);
            auto out = mc.pieceToVar();
            auto* pagesArr = out.getProperty("pages", juce::var()).getArray();
            auto* arcsArr = (pagesArr != nullptr && ! pagesArr->isEmpty())
                                ? pagesArr->getReference(0).getProperty("arcs", juce::var()).getArray()
                                : nullptr;
            double wid1 = -1.0, wid3 = -1.0, amp1 = -1.0, amp3 = -1.0;
            if (arcsArr != nullptr)
                for (const auto& av : *arcsArr)
                {
                    const int id = (int) av.getProperty("id", -1);
                    if (id == 1)
                    {
                        wid1 = (double) av.getProperty("waveformId", -1.0);
                        amp1 = (double) av.getProperty("intensity", -1.0);
                    }
                    else if (id == 3)
                    {
                        wid3 = (double) av.getProperty("waveformId", -1.0);
                        amp3 = (double) av.getProperty("intensity", -1.0);
                    }
                }
            check(std::abs(wid1 - 2.0) < 1e-6 && std::abs(amp1 - 0.5) < 1e-6
                  && std::abs(wid3 - 2.0) < 1e-6 && std::abs(amp3 - 0.5) < 1e-6,
                  "toolbar wave/intensity edit all selected arcs",
                  juce::String(wid1) + "/" + juce::String(amp1) + " "
                      + juce::String(wid3) + "/" + juce::String(amp3));

            clickTab("Sample");
            check(ref->isVisible() && ref->getWidth() > 0,
                  "the Sample tab has the Ref control");
            sc->setSelectedArcs({2, 4});
            ref->setValue(330.0, juce::sendNotificationSync);
            out = mc.pieceToVar();
            pagesArr = out.getProperty("pages", juce::var()).getArray();
            arcsArr = (pagesArr != nullptr && ! pagesArr->isEmpty())
                          ? pagesArr->getReference(0).getProperty("arcs", juce::var()).getArray()
                          : nullptr;
            double rf2 = -1.0, rf4 = -1.0;
            if (arcsArr != nullptr)
                for (const auto& av : *arcsArr)
                {
                    const int id = (int) av.getProperty("id", -1);
                    if (id == 2) rf2 = (double) av.getProperty("refFreq", -1.0);
                    else if (id == 4) rf4 = (double) av.getProperty("refFreq", -1.0);
                }
            check(std::abs(rf2 - 330.0) < 1e-6 && std::abs(rf4 - 330.0) < 1e-6,
                  "Ref retunes all selected sample arcs",
                  juce::String(rf2) + "/" + juce::String(rf4));

            sample->setSelectedId(2, juce::sendNotificationSync); // slot id 2
            out = mc.pieceToVar();
            pagesArr = out.getProperty("pages", juce::var()).getArray();
            arcsArr = (pagesArr != nullptr && ! pagesArr->isEmpty())
                          ? pagesArr->getReference(0).getProperty("arcs", juce::var()).getArray()
                          : nullptr;
            double sid2 = -1.0, sid4 = -1.0;
            if (arcsArr != nullptr)
                for (const auto& av : *arcsArr)
                {
                    const int id = (int) av.getProperty("id", -1);
                    if (id == 2) sid2 = (double) av.getProperty("sampleId", -1.0);
                    else if (id == 4) sid4 = (double) av.getProperty("sampleId", -1.0);
                }
            check(std::abs(sid2 - 2.0) < 1e-6 && std::abs(sid4 - 2.0) < 1e-6,
                  "the sample slot applies to all selected sample arcs",
                  juce::String(sid2) + "/" + juce::String(sid4));

            clickTab("Live");
            check(ref->isVisible() && ref->getWidth() > 0,
                  "the Live tab has the Ref control");

            // arc ids repeat across pages: a list click must use the
            // row's page, not the first arc with that id
            {
                const juce::String twoPages =
                    "{\"pages\":["
                    "{\"duration\":4,\"nextArcId\":2,\"arcs\":["
                    "{\"id\":1,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":0.8,"
                    "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":880}]}]},"
                    "{\"duration\":4,\"nextArcId\":2,\"arcs\":["
                    "{\"id\":1,\"mode\":3,\"pmRatio\":3.5,\"pmIndex\":4.5,"
                    "\"pmFeedback\":0.25,\"pmOps\":4,\"intensity\":0.8,"
                    "\"points\":[{\"t\":0,\"f\":330},{\"t\":2,\"f\":660}]}]}]}";
                mc.loadFromVar(juce::JSON::parse(twoPages));
                mc.timerCallback();
                ArcListPanel* panel = nullptr;
                for (int i = 0; i < mc.getNumChildComponents() && panel == nullptr; ++i)
                    panel = dynamic_cast<ArcListPanel*>(mc.getChildComponent(i));
                auto* pr = dynamic_cast<juce::Slider*>(findByName(mc, "pmRatioSlider"));
                auto* pmTab = dynamic_cast<juce::Button*>(findByName(mc, "PM"));
                check(panel != nullptr && sc != nullptr && pr != nullptr && pmTab != nullptr,
                      "page-specific arc list test setup");
                if (panel != nullptr && sc != nullptr && pr != nullptr && pmTab != nullptr)
                {
                    panel->onArcClicked(1, 1, false);
                    check(sc->getLayer() == 3 && pmTab->getToggleState(),
                          "arc list uses the row's page, not the first matching id");
                    check(std::abs(pr->getValue() - 3.5) < 1e-6,
                          "arc list loads the page's own arc",
                          juce::String(pr->getValue()));
                    check(! panel->isArcSelected(0, 1) && panel->isArcSelected(1, 1),
                          "arc list highlights only the selected page's row");
                }
            }
        }
    }

    // 21c. v1.26: a generated PM arc is born with the current PM toolbar
    // values (the generator used to leave the per-arc defaults).
    // The preview is committed through the generator sidebar, a panel the build
    // without the integration has no door to, so these rows exist only with it.
#if GUERRERO_INTEGRATION
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* pmTab = dynamic_cast<juce::Button*>(findByName(mc, "PM"));
        auto* pr = dynamic_cast<juce::Slider*>(findByName(mc, "pmRatioSlider"));
        auto* pi = dynamic_cast<juce::Slider*>(findByName(mc, "pmIndexSlider"));
        auto* fb = dynamic_cast<juce::Slider*>(findByName(mc, "pmFeedbackSlider"));
        auto* ops = dynamic_cast<juce::ComboBox*>(findByName(mc, "pmOpsBox"));
        auto* gen = dynamic_cast<juce::ComboBox*>(findByName(mc, "genBox"));
        check(pmTab != nullptr && pr != nullptr && pi != nullptr && fb != nullptr
              && ops != nullptr && gen != nullptr,
              "PM current-voice test setup");
        if (pmTab != nullptr && pr != nullptr && pi != nullptr && fb != nullptr
            && ops != nullptr && gen != nullptr)
        {
            pmTab->setToggleState(true, juce::dontSendNotification);
            pmTab->onClick();
            pr->setValue(3.5, juce::sendNotificationSync);
            pi->setValue(4.5, juce::sendNotificationSync);
            fb->setValue(0.25, juce::sendNotificationSync);
            ops->setSelectedId(2, juce::sendNotificationSync); // 4-op
            gen->setSelectedId(1, juce::sendNotificationSync); // stochastic arborescence
#if GUERRERO_INTEGRATION
            // The Lab previews first. The standalone toolbar commits on selection.
            SelfTestAccess::applyGeneratorSidebar(mc);
#endif

            auto out = mc.pieceToVar();
            auto* pagesArr = out.getProperty("pages", juce::var()).getArray();
            auto* arcsArr = (pagesArr != nullptr && ! pagesArr->isEmpty())
                                ? pagesArr->getReference(0).getProperty("arcs", juce::var()).getArray()
                                : nullptr;
            double ratio = -1.0, index = -1.0, feedback = -1.0;
            int pmOps = -1;
            if (arcsArr != nullptr)
                for (const auto& av : *arcsArr)
                    if ((int) av.getProperty("mode", -1) == 3)
                    {
                        ratio = (double) av.getProperty("pmRatio", -1.0);
                        index = (double) av.getProperty("pmIndex", -1.0);
                        feedback = (double) av.getProperty("pmFeedback", -1.0);
                        pmOps = (int) av.getProperty("pmOps", -1);
                        break;
                    }
            check(std::abs(ratio - 3.5) < 1e-6 && std::abs(index - 4.5) < 1e-6
                  && std::abs(feedback - 0.25) < 1e-6 && pmOps == 4,
                  "generated PM arcs use the current PM controls",
                  juce::String(ratio) + "/" + juce::String(index) + "/"
                      + juce::String(feedback) + "/" + juce::String(pmOps));
        }
    }
#endif

}

void upic::runWidgetChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 21d. v1.27: the bottom wavetable editor edits a shared wave. With a
    // selection it must fork a private copy instead of changing every arc
    // that names the same wave (the top dropdown still assigns normally).
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        const juce::String json =
            "{\"pages\":[{\"duration\":4,\"nextArcId\":3,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]},"
            "{\"id\":2,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":330},{\"t\":2,\"f\":660}]}]}]}";
        mc.loadFromVar(juce::JSON::parse(json));
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* sc = dynamic_cast<ScoreEditor*>(findByName(mc, "score"));
        auto* saw = dynamic_cast<juce::Button*>(findByName(mc, "Saw"));
        auto* we = dynamic_cast<WaveformEditor*>(findByName(mc, "waveEd"));
        check(sc != nullptr && saw != nullptr && we != nullptr,
              "wavetable edit test setup");
        if (sc != nullptr && saw != nullptr && we != nullptr)
        {
            auto arcWids = [&](int& wid1, int& wid2)
            {
                wid1 = wid2 = -1;
                auto out = mc.pieceToVar();
                auto* pagesArr = out.getProperty("pages", juce::var()).getArray();
                auto* arcsArr = (pagesArr != nullptr && ! pagesArr->isEmpty())
                                    ? pagesArr->getReference(0).getProperty("arcs", juce::var()).getArray()
                                    : nullptr;
                if (arcsArr != nullptr)
                    for (const auto& av : *arcsArr)
                    {
                        const int id = (int) av.getProperty("id", -1);
                        if (id == 1) wid1 = (int) av.getProperty("waveformId", -1);
                        else if (id == 2) wid2 = (int) av.getProperty("waveformId", -1);
                    }
            };

            sc->setSelectedArcs({1});
            saw->onClick();
            int wid1 = -1, wid2 = -1;
            arcWids(wid1, wid2);
            auto out = mc.pieceToVar();
            auto* wavesArr = out.getProperty("waveforms", juce::var()).getArray();
            double oldAt256 = 0.0, newAt256 = 0.0;
            if (wavesArr != nullptr)
                for (const auto& wv : *wavesArr)
                {
                    const int id = (int) wv.getProperty("id", -1);
                    if (id != 0 && id != wid1) continue;
                    auto* samples = wv.getProperty("samples", juce::var()).getArray();
                    if (samples != nullptr && samples->size() > 256)
                    {
                        const double v = (double) samples->getReference(256);
                        if (id == 0) oldAt256 = v;
                        else newAt256 = v;
                    }
                }
            check(wid1 != 0 && wid2 == 0,
                  "wavetable shape edit gives the selection a private copy",
                  juce::String(wid1) + "/" + juce::String(wid2));
            check(std::abs(oldAt256 - 1.0) < 0.01 && newAt256 < 0.2,
                  "the old wavetable is untouched and the selection gets the saw",
                  juce::String(oldAt256, 3) + "/" + juce::String(newAt256, 3));

            // Drawing in the same editor uses the same fork path.
            mc.loadFromVar(juce::JSON::parse(json));
            sc->setSelectedArcs({1});
            const auto now = juce::Time::getCurrentTime();
            const auto src = juce::Desktop::getInstance().getMainMouseSource();
            auto plot = we->getLocalBounds().toFloat().reduced (6);
            plot.removeFromTop (18);
            const auto p = plot.getCentre();
            juce::MouseEvent down(src, p, juce::ModifierKeys(), 1.0f,
                                  0.0f, 0.0f, 0.0f, 0.0f, we, we, now, p, now, 1, false);
            we->mouseDown(down);
            we->mouseUp(down);
            arcWids(wid1, wid2);
            check(wid1 != 0 && wid2 == 0,
                  "drawing a wavetable also forks only the selection",
                  juce::String(wid1) + "/" + juce::String(wid2));
        }
    }

    // 21e. v1.27: double-click Stop rewinds; Clear warns and only deletes
    // after the red confirm button is pressed.
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        const juce::String json =
            "{\"pages\":[{\"duration\":4,\"nextArcId\":3,\"arcs\":["
            "{\"id\":1,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":220},{\"t\":2,\"f\":440}]},"
            "{\"id\":2,\"mode\":0,\"waveformId\":0,\"envelopeId\":0,\"intensity\":0.8,"
            "\"points\":[{\"t\":0,\"f\":330},{\"t\":2,\"f\":660}]}]}]}";
        mc.loadFromVar(juce::JSON::parse(json));
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* sc = dynamic_cast<ScoreEditor*>(findByName(mc, "score"));
        auto* stop = dynamic_cast<juce::Button*>(findByName(mc, "Stop"));
        auto* time = dynamic_cast<juce::Label*>(findByName(mc, "timeLab"));
        auto* clear = dynamic_cast<juce::Button*>(findByName(mc, "clearBtn"));
        auto* overlay = dynamic_cast<juce::Component*>(findByName(mc, "clearOverlay"));
        auto* confirm = dynamic_cast<juce::Button*>(findByName(mc, "clearConfirmBtn"));
        auto* cancel = dynamic_cast<juce::Button*>(findByName(mc, "clearCancelBtn"));
        check(sc != nullptr && stop != nullptr && time != nullptr && clear != nullptr
              && overlay != nullptr && confirm != nullptr && cancel != nullptr,
              "transport safety test setup");
        if (sc != nullptr && stop != nullptr && time != nullptr && clear != nullptr
            && overlay != nullptr && confirm != nullptr && cancel != nullptr)
        {
            sc->scrubTo(sc->getLocalBounds().toFloat().getCentreX());
            mc.timerCallback();
            const auto before = time->getText();
            stop->onClick();
            stop->onClick();
            mc.timerCallback();
            const auto after = time->getText();
            check(after.startsWith("0.0") && ! before.startsWith("0.0"),
                  "double-click Stop returns to the start",
                  before + " -> " + after);

            check(clear->findColour(juce::TextButton::buttonColourId)
                      == juce::Colour(0xff7a2a2a),
                  "Clear is coloured as a destructive action");
            clear->onClick();
            check(overlay->isVisible(),
                  "Clear opens a warning before deleting");
            auto arcCount = [](const juce::var& v)
            {
                auto* pagesArr = v.getProperty("pages", juce::var()).getArray();
                auto* arcsArr = (pagesArr != nullptr && ! pagesArr->isEmpty())
                                    ? pagesArr->getReference(0).getProperty("arcs", juce::var()).getArray()
                                    : nullptr;
                return arcsArr != nullptr ? arcsArr->size() : -1;
            };
            check(arcCount(mc.pieceToVar()) == 2,
                  "the warning leaves the arcs intact until confirmation");
            cancel->onClick();
            check(! overlay->isVisible() && arcCount(mc.pieceToVar()) == 2,
                  "Cancel closes the warning and leaves the arcs intact");
            clear->onClick();
            confirm->onClick();
            check(arcCount(mc.pieceToVar()) == 0 && ! overlay->isVisible(),
                  "confirming Clear deletes the page and closes the warning");
        }
    }

    // 21f. v1.33.5 (L7): the button pictograms and the unified sliders.
    //     - every icon the button map names has to exist, and every
    //       embedded icon has to parse (a broken SVG would quietly leave
    //       a button without its pictogram)
    //     - every numeric slider wears the same colours now (the Master
    //       Volume treatment), so the rows read as one family
    //     - the captions stay: an icon is added, never a replacement
    {
        int missing = 0;
        for (const auto& mapping : upic::buttonIcons::buttonMappings)
            if (upic::buttonIcons::find (mapping.icon) == nullptr) ++missing;
        check (missing == 0, "every button mapping has an icon",
               juce::String (missing) + " missing");

        int broken = 0;
        for (const auto& definition : upic::buttonIcons::definitions)
            if (upic::buttonIcons::find (definition.name) == nullptr) ++broken;
        check (broken == 0, "every embedded icon parses",
               juce::String (broken) + " broken");

        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize (1280, 800);

        std::function<void (juce::Component&, std::vector<juce::Slider*>&)> collectSliders =
            [&collectSliders] (juce::Component& c, std::vector<juce::Slider*>& out)
            {
                if (auto* s = dynamic_cast<juce::Slider*> (&c)) out.push_back (s);
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    collectSliders (*c.getChildComponent (i), out);
            };
        std::vector<juce::Slider*> sliders;
        collectSliders (mc, sliders);

        int offTheme = 0;
        for (auto* s : sliders)
            if (s->findColour (juce::Slider::backgroundColourId)  != juce::Colour (0xff4a4a5c)
             || s->findColour (juce::Slider::trackColourId)       != juce::Colour (0xff5ac8fa)
             || s->findColour (juce::Slider::thumbColourId)       != juce::Colour (0xffe6f4ff)
             || s->findColour (juce::Slider::textBoxTextColourId) != juce::Colour (0xfff2f2f7))
                ++offTheme;
        check (sliders.size() >= 24 && offTheme == 0,
               "all the numeric sliders wear the same colours",
               juce::String (sliders.size()) + " sliders, "
                   + juce::String (offTheme) + " off theme");

        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        auto* play = dynamic_cast<juce::Button*> (findByName (mc, "Play"));
        auto* sine = dynamic_cast<juce::TextButton*> (findByName (mc, "wSine"));
        check (play != nullptr && play->getButtonText() == "Play"
               && upic::buttonIcons::drawableFor (*play) != nullptr,
               "a button keeps its caption and gains an icon");
        check (sine != nullptr && sine->getButtonText() == "Sine"
               && upic::buttonIcons::drawableFor (*sine) != nullptr
               && upic::buttonIcons::compactShapeButton (*sine),
               "a narrow preset keeps its caption and gains its shape");

        // Drawing tools keep their IDs as new tools are added, and each
        // selector item maps to its tool and icon.
        auto* toolBox = dynamic_cast<juce::ComboBox*> (findByName (mc, "toolBox"));
        check (toolBox != nullptr && toolBox->getNumItems() == 12
               && toolBox->getItemId (6) == 7
               && toolBox->getItemText (6) == "Polyline"
               && toolBox->getItemId (7) == 8
               && toolBox->getItemText (7) == "Shape"
               && toolBox->getItemId (8) == 9
               && toolBox->getItemText (8) == "Cut/Join"
               && toolBox->getItemId (9) == 10
               && toolBox->getItemText (9) == "Stamp"
               && toolBox->getItemId (10) == 11
               && toolBox->getItemText (10) == "Measure"
               && toolBox->getItemId (11) == 12
               && toolBox->getItemText (11) == "Points",
               "D8 the selector includes Points and preserves the earlier drawing tool IDs",
               toolBox != nullptr ? juce::String (toolBox->getNumItems()) + " items"
                                  : juce::String ("no toolBox"));
        if (toolBox != nullptr)
        {
            toolBox->setSelectedId (7, juce::sendNotificationSync);
            check (SelfTestAccess::scoreEditor (mc).getTool() == ScoreEditor::Polyline
                   && upic::buttonIcons::toolDrawable (*toolBox) != nullptr,
                   "D1 tool id 7 maps to the Polyline tool and draws its icon",
                   juce::String ((int) SelfTestAccess::scoreEditor (mc).getTool()));

            toolBox->setSelectedId (8, juce::sendNotificationSync);
            check (SelfTestAccess::scoreEditor (mc).getTool() == ScoreEditor::Shape
                   && upic::buttonIcons::toolDrawable (*toolBox) != nullptr,
                   "D2 tool id 8 maps to the Shape tool and draws its icon",
                   juce::String ((int) SelfTestAccess::scoreEditor (mc).getTool()));

            toolBox->setSelectedId (9, juce::sendNotificationSync);
            check (SelfTestAccess::scoreEditor (mc).getTool() == ScoreEditor::Cut
                   && upic::buttonIcons::toolDrawable (*toolBox) != nullptr,
                   "D3 tool id 9 maps to the Cut tool and draws its icon",
                   juce::String ((int) SelfTestAccess::scoreEditor (mc).getTool()));

            toolBox->setSelectedId (10, juce::sendNotificationSync);
            check (SelfTestAccess::scoreEditor (mc).getTool() == ScoreEditor::Stamp
                   && upic::buttonIcons::toolDrawable (*toolBox) != nullptr,
                   "D5 tool id 10 maps to the Stamp tool and draws its icon",
                   juce::String ((int) SelfTestAccess::scoreEditor (mc).getTool()));

            toolBox->setSelectedId (11, juce::sendNotificationSync);
            check (SelfTestAccess::scoreEditor (mc).getTool() == ScoreEditor::Measure
                   && upic::buttonIcons::toolDrawable (*toolBox) != nullptr,
                   "D6 tool id 11 maps to the Measure tool and draws its icon",
                   juce::String ((int) SelfTestAccess::scoreEditor (mc).getTool()));

            // D6: the view-only overlay inside the whole shell leaves the page,
            // document revision, undo depth and publish counts untouched.
            auto& med = SelfTestAccess::scoreEditor (mc);
            if (med.getWidth() < 100 || med.getHeight() < 100)
                med.setSize (800, 400);
            const upic::Page& pg = HostTestAccess::page (mc);
            const size_t arcsBefore = pg.arcs.size();
            const int nextIdBefore = pg.nextArcId;
            const auto revBefore = SelfTestAccess::document (mc).revision();
            const int undoBefore = mc.undoDepth();
            const auto pubBefore = SelfTestAccess::snapshotPublisher (mc).publishCount();
            const auto modelPubBefore = (uint64_t) mc.modelSnapshotPublishCount();

            const auto pA = juce::Point<float> (med.timeToX (0.5), med.freqToY (220.0));
            const auto pB = juce::Point<float> (med.timeToX (1.0), med.freqToY (440.0));
            const auto now = juce::Time::getCurrentTime();
            const auto src = juce::Desktop::getInstance().getMainMouseSource();
            med.mouseDown (juce::MouseEvent (src, pA, juce::ModifierKeys(), 1.0f,
                                             0.0f, 0.0f, 0.0f, 0.0f, &med, &med,
                                             now, pA, now, 1, false));
            med.mouseDrag (juce::MouseEvent (src, pB, juce::ModifierKeys(), 1.0f,
                                             0.0f, 0.0f, 0.0f, 0.0f, &med, &med,
                                             now, pA, now, 1, true));
            med.mouseUp (juce::MouseEvent (src, pB, juce::ModifierKeys(), 1.0f,
                                           0.0f, 0.0f, 0.0f, 0.0f, &med, &med,
                                           now, pA, now, 1, false));

            const auto mr = SelfTestAccess::measureReadout (med);
            check (SelfTestAccess::measureShown (med) && mr.ratioNumerator == 2
                   && mr.ratioDenominator == 1,
                   "D6 the shell's Measure drag produces the octave readout",
                   juce::String (mr.ratioNumerator) + "/" + juce::String (mr.ratioDenominator));

            const upic::Page& after = HostTestAccess::page (mc);
            check (after.arcs.size() == arcsBefore && after.nextArcId == nextIdBefore
                   && SelfTestAccess::document (mc).revision() == revBefore
                   && mc.undoDepth() == undoBefore
                   && SelfTestAccess::snapshotPublisher (mc).publishCount() == pubBefore
                   && (uint64_t) mc.modelSnapshotPublishCount() == modelPubBefore,
                   "D6 the overlay leaves page, revision, undo depth and publish counts untouched",
                   juce::String (revBefore) + " -> "
                       + juce::String (SelfTestAccess::document (mc).revision()));

            const bool esc = med.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey));
            check (esc && ! SelfTestAccess::measureShown (med)
                   && SelfTestAccess::document (mc).revision() == revBefore
                   && mc.undoDepth() == undoBefore
                   && SelfTestAccess::snapshotPublisher (mc).publishCount() == pubBefore
                   && (uint64_t) mc.modelSnapshotPublishCount() == modelPubBefore,
                   "D6 Esc clears the shell's overlay without revising or publishing");

            toolBox->setSelectedId (12, juce::sendNotificationSync);
            check (SelfTestAccess::scoreEditor (mc).getTool() == ScoreEditor::Points
                   && upic::buttonIcons::toolDrawable (*toolBox) != nullptr,
                   "D8 tool id 12 maps to the Points tool and draws its icon");

            toolBox->setSelectedId (1, juce::sendNotificationSync);
        }

        // D2: the options opener is on the Tools card and opens the compact
        // card; the shape selector edits the editor's settings and the
        // session carries them.
        auto* optionsBtn = dynamic_cast<juce::TextButton*> (findByName (mc, "toolOptionsBtn"));
        check (optionsBtn != nullptr,
               "D2 the Tools card carries the options opener");
        if (optionsBtn != nullptr)
        {
            optionsBtn->onClick();
            auto* popup = findByName (mc, "toolOptionsPopup");
            check (popup != nullptr && popup->isVisible()
                   && SelfTestAccess::toolOptionsVisible (mc),
                   "D2 the options opener shows the tool options card");

            auto* shapeBox = dynamic_cast<juce::ComboBox*> (findByName (mc, "toolShapeBox"));
            check (shapeBox != nullptr && shapeBox->getNumItems()
                       == (int) upic::draw_shapes::Kind::count,
                   "D2 the options card lists every shape and generator",
                   shapeBox != nullptr ? juce::String (shapeBox->getNumItems()) + " items"
                                       : juce::String ("no toolShapeBox"));
            if (shapeBox != nullptr)
            {
                shapeBox->setSelectedId (9, juce::sendNotificationSync);
                check (SelfTestAccess::scoreEditor (mc).getShapeSettings().kind
                           == upic::draw_shapes::Kind::RandomWalk,
                       "D2 the shape selector edits the Shape tool's kind",
                       juce::String ((int) SelfTestAccess::scoreEditor (mc)
                                         .getShapeSettings().kind));
            }

            const auto saved = mc.sessionSettingsToVar();
            check (saved.hasProperty ("shapeKind")
                   && (int) saved.getProperty ("shapeKind", -1)
                          == (int) upic::draw_shapes::Kind::RandomWalk,
                   "D2 the session carries the Shape tool's kind",
                   juce::String ((int) saved.getProperty ("shapeKind", -1)));

            mc.sessionSettingsFromVar (juce::JSON::parse (
                "{\"shapeKind\":3,\"shapeCycles\":7,\"shapePhase\":0.25,"
                "\"shapeSeed\":42,\"shapeWalkStep\":0.3,\"shapeDirection\":-1}"));
            const auto& restored = SelfTestAccess::scoreEditor (mc).getShapeSettings();
            check (restored.kind == upic::draw_shapes::Kind::Exponential
                   && std::abs (restored.cycles - 7.0) < 1e-9
                   && std::abs (restored.phase - 0.25) < 1e-9
                   && restored.seed == 42
                   && std::abs (restored.walkStep - 0.3) < 1e-9
                   && restored.direction == -1,
                   "D2 the Shape tool's options survive a session round trip",
                   juce::String ((int) restored.kind) + ", "
                       + juce::String (restored.cycles, 2) + ", "
                       + juce::String (restored.seed));

            // D4: the symmetry and harmonic brush share the card and the
            // session-settings round trip.
            auto* symBox = dynamic_cast<juce::ComboBox*> (findByName (mc, "toolSymmetryBox"));
            check (symBox != nullptr && symBox->getNumItems() == 4
                   && symBox->getItemText (0) == "Off"
                   && symBox->getItemText (1) == "Mirror in time"
                   && symBox->getItemText (2) == "Mirror in pitch"
                   && symBox->getItemText (3) == "Both",
                   "D4 the options card lists the four symmetry modes",
                   symBox != nullptr ? juce::String (symBox->getNumItems()) + " items"
                                     : juce::String ("no toolSymmetryBox"));
            if (symBox != nullptr)
            {
                symBox->setSelectedId (2, juce::sendNotificationSync);
                auto* axisToggle = dynamic_cast<juce::ToggleButton*> (
                    findByName (mc, "toolSymmetryAxisToggle"));
                auto* axisTime = dynamic_cast<juce::Slider*> (
                    findByName (mc, "toolAxisTimeSlider"));
                auto* axisPitch = dynamic_cast<juce::Slider*> (
                    findByName (mc, "toolAxisPitchSlider"));
                auto* harmonics = dynamic_cast<juce::TextEditor*> (
                    findByName (mc, "toolHarmonicsEdit"));
                check (axisToggle != nullptr && axisTime != nullptr
                       && axisPitch != nullptr && harmonics != nullptr,
                       "D4 the options card carries the symmetry axis and harmonic controls");
                if (axisToggle != nullptr)
                    axisToggle->setToggleState (true, juce::sendNotificationSync);
                if (axisTime != nullptr)
                    axisTime->setValue (0.25, juce::sendNotificationSync);
                if (axisPitch != nullptr)
                    axisPitch->setValue (0.75, juce::sendNotificationSync);
                if (harmonics != nullptr)
                {
                    harmonics->setText ("12, 7, -5", true);
                    // JUCE posts the text change to the message queue; the
                    // callback is the card's handler, so invoke it directly.
                    if (harmonics->onTextChange != nullptr) harmonics->onTextChange();
                }

                const auto& symNow = SelfTestAccess::scoreEditor (mc).getSymmetrySettings();
                check (symNow.mode == upic::symmetry::Mode::TimeMirror
                       && symNow.customAxis
                       && std::abs (symNow.axisTime - 0.25) < 1e-9
                       && std::abs (symNow.axisPitch - 0.75) < 1e-9
                       && symNow.intervals == std::vector<int> ({ 12, 7, -5 }),
                       "D4 the symmetry controls edit the editor's brush settings",
                       juce::String ((int) symNow.mode) + ", "
                           + juce::String ((int) symNow.intervals.size()) + " intervals");

                const auto symSaved = mc.sessionSettingsToVar();
                check (symSaved.hasProperty ("symmetryMode")
                       && (int) symSaved.getProperty ("symmetryMode", -1) == 1
                       && (bool) symSaved.getProperty ("symmetryCustomAxis", false)
                       && std::abs ((double) symSaved.getProperty ("symmetryAxisTime", 0.0) - 0.25) < 1e-9
                       && std::abs ((double) symSaved.getProperty ("symmetryAxisPitch", 0.0) - 0.75) < 1e-9
                       && symSaved.getProperty ("symmetryIntervals", juce::String()).toString()
                              == "12, 7, -5",
                       "D4 the session carries the symmetry and harmonic brush options",
                       symSaved.getProperty ("symmetryIntervals", juce::String()).toString());

                mc.sessionSettingsFromVar (juce::JSON::parse (
                    "{\"symmetryMode\":3,\"symmetryCustomAxis\":true,"
                    "\"symmetryAxisTime\":0.2,\"symmetryAxisPitch\":0.8,"
                    "\"symmetryIntervals\":\"12, -5, 0, 12\"}"));
                const auto& symRestored = SelfTestAccess::scoreEditor (mc).getSymmetrySettings();
                auto* tips = dynamic_cast<ToolOptionsPopup*> (popup);
                check (symRestored.mode == upic::symmetry::Mode::Both
                       && symRestored.customAxis
                       && std::abs (symRestored.axisTime - 0.2) < 1e-9
                       && std::abs (symRestored.axisPitch - 0.8) < 1e-9
                       && symRestored.intervals == std::vector<int> ({ 12, -5 })
                       && tips != nullptr
                       && tips->symmetryBox.getSelectedId() == 4
                       && tips->axisToggle.getToggleState()
                       && std::abs (tips->axisTimeSlider.getValue() - 0.2) < 1e-6
                       && std::abs (tips->axisPitchSlider.getValue() - 0.8) < 1e-6
                       && tips->harmonicsEdit.getText() == "12, -5"
                       && tips->axisTimeSlider.isEnabled(),
                       "D4 the symmetry settings survive a session round trip into the card",
                       juce::String ((int) symRestored.mode) + ", "
                           + juce::String ((int) symRestored.intervals.size()));

                mc.sessionSettingsFromVar (juce::JSON::parse ("{\"shapeKind\":0}"));
                const auto& symDefault = SelfTestAccess::scoreEditor (mc).getSymmetrySettings();
                check (symDefault.mode == upic::symmetry::Mode::Off
                       && ! symDefault.customAxis && symDefault.intervals.empty(),
                       "D4 a session without the symmetry keys restores the brush off");

                mc.sessionSettingsFromVar (saved);
            }

            // D5: the stamp and repeat brush shares the card and the
            // session-settings round trip.
            {
                auto* stampModeBox = dynamic_cast<juce::ComboBox*> (
                    findByName (mc, "toolStampSpacingModeBox"));
                auto* stampSpacing = dynamic_cast<juce::Slider*> (
                    findByName (mc, "toolStampSpacingSlider"));
                auto* stampFollow = dynamic_cast<juce::ToggleButton*> (
                    findByName (mc, "toolStampFollowPitchToggle"));
                auto* stampMax = dynamic_cast<juce::Slider*> (
                    findByName (mc, "toolStampMaxCopiesSlider"));
                check (stampModeBox != nullptr && stampModeBox->getNumItems() == 2
                       && stampModeBox->getItemText (0) == "Seconds"
                       && stampModeBox->getItemText (1) == "Grid steps"
                       && stampSpacing != nullptr && stampFollow != nullptr
                       && stampMax != nullptr,
                       "D5 the options card carries the stamp spacing, follow-pitch and max-copy controls");
                if (stampModeBox != nullptr && stampSpacing != nullptr
                    && stampFollow != nullptr && stampMax != nullptr)
                {
                    stampModeBox->setSelectedId (2, juce::sendNotificationSync);
                    stampSpacing->setValue (4.0, juce::sendNotificationSync);
                    stampFollow->setToggleState (true, juce::sendNotificationSync);
                    stampMax->setValue (25.0, juce::sendNotificationSync);

                    const auto& stampNow = SelfTestAccess::scoreEditor (mc).getStampSettings();
                    check (stampNow.spacingMode == upic::stamp::SpacingMode::GridSteps
                           && stampNow.spacingSteps == 4
                           && stampNow.followPitch
                           && stampNow.maxCopies == 25
                           && std::abs (stampNow.spacingSeconds - 0.5) < 1e-9,
                           "D5 the stamp controls edit the editor's stamp settings",
                           juce::String ((int) stampNow.spacingMode) + ", "
                               + juce::String (stampNow.spacingSteps) + " steps");

                    const auto stampSaved = mc.sessionSettingsToVar();
                    check (stampSaved.hasProperty ("stampSpacingMode")
                           && (int) stampSaved.getProperty ("stampSpacingMode", -1) == 1
                           && std::abs ((double) stampSaved.getProperty ("stampSpacingSeconds", 0.0) - 0.5) < 1e-9
                           && (int) stampSaved.getProperty ("stampSpacingSteps", 0) == 4
                           && (bool) stampSaved.getProperty ("stampFollowPitch", false)
                           && (int) stampSaved.getProperty ("stampMaxCopies", 0) == 25,
                           "D5 the session carries the stamp and repeat brush options",
                           juce::String ((int) stampSaved.getProperty ("stampMaxCopies", -1)));

                    mc.sessionSettingsFromVar (juce::JSON::parse (
                        "{\"stampSpacingMode\":1,\"stampSpacingSeconds\":0.8,"
                        "\"stampSpacingSteps\":3,\"stampFollowPitch\":false,"
                        "\"stampMaxCopies\":12}"));
                    const auto& stampRestored = SelfTestAccess::scoreEditor (mc).getStampSettings();
                    auto* stampTips = dynamic_cast<ToolOptionsPopup*> (popup);
                    check (stampRestored.spacingMode == upic::stamp::SpacingMode::GridSteps
                           && std::abs (stampRestored.spacingSeconds - 0.8) < 1e-9
                           && stampRestored.spacingSteps == 3
                           && ! stampRestored.followPitch
                           && stampRestored.maxCopies == 12
                           && stampTips != nullptr
                           && stampTips->stampSpacingModeBox.getSelectedId() == 2
                           && std::abs (stampTips->stampSpacingSlider.getValue() - 3.0) < 1e-6
                           && ! stampTips->stampFollowPitchToggle.getToggleState()
                           && std::abs (stampTips->stampMaxCopiesSlider.getValue() - 12.0) < 1e-6,
                           "D5 the stamp settings survive a session round trip into the card",
                           juce::String (stampRestored.maxCopies));

                    mc.sessionSettingsFromVar (juce::JSON::parse ("{\"shapeKind\":0}"));
                    const auto& stampDefault = SelfTestAccess::scoreEditor (mc).getStampSettings();
                    check (stampDefault.spacingMode == upic::stamp::SpacingMode::Seconds
                           && std::abs (stampDefault.spacingSeconds - 0.5) < 1e-9
                           && stampDefault.spacingSteps == 1
                           && ! stampDefault.followPitch
                           && stampDefault.maxCopies == 64,
                           "D5 a session without the stamp keys restores the stamp defaults",
                           juce::String (stampDefault.maxCopies));

                    mc.sessionSettingsFromVar (saved);
                }
            }

            // D7: snap to geometry lives in the card's snap section and as a
            // quick toggle in the Tools group, and both share the session's
            // snapToGeometry view preference.
            {
                auto* snapTip = dynamic_cast<ToolOptionsPopup*> (popup);
                auto* geoBtn = dynamic_cast<juce::ToggleButton*> (
                    findByName (mc, "snapToGeoBtn"));
                check (snapTip != nullptr && geoBtn != nullptr
                       && snapTip->snapToGeometryToggle.getName() == "toolSnapToGeometryToggle"
                       && snapTip->snapToGeometryToggle.getButtonText() == "Snap to geometry"
                       && ! snapTip->getSnapToGeometry()
                       && ! SelfTestAccess::scoreEditor (mc).getSnapToGeometry()
                       && ! geoBtn->getToggleState()
                       && geoBtn->getButtonText() == "Snap to geometry"
                       && upic::buttonIcons::declaredRole (*geoBtn)
                              == upic::ui_metrics::control_roles::parameterSwitch,
                       "D7 the card and the Tools group start with snap to geometry off");
                if (snapTip != nullptr && geoBtn != nullptr)
                {
                    check (snapTip->stampMaxCopiesSlider.getBottom()
                               <= snapTip->snapToGeometryToggle.getY()
                           && snapTip->snapToGeometryToggle.getBottom() <= snapTip->doneBtn.getY()
                           && snapTip->doneBtn.getBottom() <= snapTip->cardRect().getBottom(),
                           "D7 the card's snap section fits inside the pinned card");

                    check (snapTip->referenceBtn.isVisible()
                               && snapTip->cardRect().contains (snapTip->referenceBtn.getBounds())
                               && snapTip->referenceBtn.getRight() <= snapTip->doneBtn.getX(),
                           "D10 the Reference layers button fits beside Done in Tool options");

                    snapTip->snapToGeometryToggle.setToggleState (true, juce::sendNotificationSync);
                    check (SelfTestAccess::scoreEditor (mc).getSnapToGeometry()
                           && geoBtn->getToggleState(),
                           "D7 the card's snap toggle edits the editor and the quick toggle");

                    const auto geoSaved = mc.sessionSettingsToVar();
                    check (geoSaved.hasProperty ("snapToGeometry")
                           && (bool) geoSaved.getProperty ("snapToGeometry", false),
                           "D7 the session carries the snap-to-geometry preference");

                    mc.sessionSettingsFromVar (juce::JSON::parse ("{\"shapeKind\":0}"));
                    check (! SelfTestAccess::scoreEditor (mc).getSnapToGeometry()
                           && ! geoBtn->getToggleState()
                           && ! snapTip->getSnapToGeometry(),
                           "D7 a session without snapToGeometry restores grid-only snapping");

                    mc.sessionSettingsFromVar (juce::JSON::parse ("{\"snapToGeometry\":true}"));
                    check (SelfTestAccess::scoreEditor (mc).getSnapToGeometry()
                           && geoBtn->getToggleState()
                           && snapTip->getSnapToGeometry(),
                           "D7 a session with snapToGeometry restores the card, the editor and the quick toggle");

                    geoBtn->setToggleState (false, juce::dontSendNotification);
                    geoBtn->onClick();
                    check (! SelfTestAccess::scoreEditor (mc).getSnapToGeometry()
                           && ! snapTip->getSnapToGeometry()
                           && ! (bool) mc.sessionSettingsToVar().getProperty ("snapToGeometry", true),
                           "D7 the quick toggle edits the editor, the card and the session");
                    geoBtn->setToggleState (true, juce::dontSendNotification);
                    geoBtn->onClick();
                    check (SelfTestAccess::scoreEditor (mc).getSnapToGeometry()
                           && snapTip->getSnapToGeometry()
                           && (bool) mc.sessionSettingsToVar().getProperty ("snapToGeometry", false),
                           "D7 turning the quick toggle back on restores every face");

                    geoBtn->setToggleState (false, juce::dontSendNotification);
                    geoBtn->onClick();
                    mc.sessionSettingsFromVar (saved);
                }
            }

            optionsBtn->onClick();
            check (! SelfTestAccess::toolOptionsVisible (mc),
                   "D2 the options opener closes the card again");

            // the round trip replaced the whole session; put it back so the
            // checks that follow see the folds and toggles they expect
            mc.sessionSettingsFromVar (saved);

            // leave the default tool and settings for the checks that follow
            SelfTestAccess::scoreEditor (mc).setShapeSettings (
                upic::draw_shapes::ShapeSettings{});
            SelfTestAccess::scoreEditor (mc).setSymmetrySettings (
                upic::symmetry::SymmetrySettings{});
            SelfTestAccess::scoreEditor (mc).setStampSettings (
                upic::stamp::StampSettings{});
            if (toolBox != nullptr)
                toolBox->setSelectedId (1, juce::sendNotificationSync);
        }
    }

}

void upic::runEnvelopeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // 23. v1.24 (wave 21): the envelope points - + adds, - removes, the
    //     ends are free and the extra points survive the piece format
    {
        auto mcHolder = std::make_unique<MainComponent>();
        auto& mc = *mcHolder;
        mc.setSize(1280, 800);
        mc.loadFromVar(juce::JSON::parse(
            "{\"envelopes\":[{\"id\":1,\"name\":\"Test\",\"points\":["
            "{\"x\":0,\"y\":0},{\"x\":0.25,\"y\":1},{\"x\":0.75,\"y\":0.2},{\"x\":1,\"y\":0}]}],"
            "\"pages\":[{\"duration\":30,\"nextArcId\":1,\"arcs\":[]}]}"));

        std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
            [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByName(*c.getChildComponent(i), n)) return r;
                return nullptr;
            };
        std::function<EnvelopeEditor*(juce::Component&)> findEnvEd =
            [&findEnvEd](juce::Component& c) -> EnvelopeEditor* {
                if (auto* ed = dynamic_cast<EnvelopeEditor*>(&c)) return ed;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findEnvEd(*c.getChildComponent(i))) return r;
                return nullptr;
            };

        auto* ed = findEnvEd(mc);
        check(ed != nullptr, "the envelope editor is present");
        if (ed != nullptr)
        {
            check(ed->pointCount() == 4, "the envelope keeps its points",
                  juce::String(ed->pointCount()));

            // select the attack point, then + splits the segment after it
            ed->selectPoint(1);
            const bool added = ed->addPoint();
            const auto mid = ed->pointAt(2);
            check(added && ed->pointCount() == 5, "the + adds a point",
                  juce::String(ed->pointCount()));
            check(std::abs(mid.x - 0.5f) < 0.005f && std::abs(mid.y - 0.6f) < 0.005f,
                  "the new point sits midway on the curve",
                  juce::String(mid.x, 3) + ", " + juce::String(mid.y, 3));
            check(ed->selectedPoint() == 2, "the new point becomes the selection");

            // a snapshot of the editor with a point selected (for eyeballing)
            {
                const juce::File png = juce::File::getSpecialLocation(juce::File::tempDirectory)
                                           .getChildFile("upic_snapshot_env.png");
                juce::Image hi = ed->createComponentSnapshot(ed->getLocalBounds(), false);
                if (hi.isValid())
                    if (auto os = png.createOutputStream())
                    {
                        juce::PNGImageFormat fmt;
                        fmt.writeImageToStream(hi, *os);
                        os->flush();
                    }
            }

            // the extra points survive a save/load round trip
            {
                auto mc2Holder = std::make_unique<MainComponent>();
                auto& mc2 = *mc2Holder;
                mc2.setSize(1280, 800);
                mc2.loadFromVar(mc.pieceToVar());
                auto* ed2 = findEnvEd(mc2);
                const auto p2 = ed2 != nullptr ? ed2->pointAt(2) : upic::EnvPoint{ -1.0f, -1.0f };
                check(ed2 != nullptr && ed2->pointCount() == 5
                      && std::abs(p2.x - 0.5f) < 0.005f && std::abs(p2.y - 0.6f) < 0.005f,
                      "the extra envelope points survive the piece format");
            }

            // - removes the selected point; two must remain
            check(ed->removePoint() && ed->pointCount() == 4 && ed->selectedPoint() == -1,
                  "the - removes the selected point");
            check(!ed->removePoint(), "the - needs a selected point");
            ed->selectPoint(0);
            check(ed->removePoint() && ed->pointCount() == 3, "an end point can be removed");

            // a curve with no point at x=0 holds its first value (a late onset)
            upic::Envelope lateOnset;
            lateOnset.points = { { 0.25f, 1.0f }, { 0.75f, 0.2f }, { 1.0f, 0.0f } };
            check(std::abs(lateOnset.valueAt(0.0f) - 1.0f) < 1.0e-6f,
                  "a curve without a 0 point holds its first value");

            // tap a spot on the curve, then + inserts exactly there
            ed->placePointAt(0.9f);
            check(ed->addPoint() && ed->pointCount() == 4, "the + uses the tapped spot");
            {
                const auto p = ed->pointAt(2);
                check(std::abs(p.x - 0.9f) < 0.005f && std::abs(p.y - 0.08f) < 0.01f,
                      "the tapped point lands on the curve",
                      juce::String(p.x, 3) + ", " + juce::String(p.y, 3));
            }

            // v1.26: Ctrl/Cmd/Shift-click adds envelope points to the
            // selection; - removes the whole selected group.
            ed->selectPoint(0);
            ed->selectPoint(2, true);
            check(ed->selectedPoints().size() == 2 && ed->selectedPoint() == 0,
                  "ctrl-click adds envelope points to the selection",
                  juce::String((int) ed->selectedPoints().size()));

            // dragging one selected point moves the whole group together
            {
                ed->selectPoint(1);
                ed->selectPoint(2, true);
                const auto p1 = ed->pointAt(1);
                const auto p2 = ed->pointAt(2);
                auto plot = ed->getLocalBounds().toFloat().reduced(6.0f);
                plot.removeFromTop(26.0f);
                auto px = [&](upic::EnvPoint p) {
                    return juce::Point<float>(plot.getX() + p.x * plot.getWidth(),
                                              plot.getBottom() - p.y * plot.getHeight());
                };
                const auto start = px(p1);
                const auto end = start + juce::Point<float>(12.0f, 0.0f);
                const auto now = juce::Time::getCurrentTime();
                const auto src = juce::Desktop::getInstance().getMainMouseSource();
                juce::MouseEvent down(src, start, juce::ModifierKeys(), 1.0f,
                                      0.0f, 0.0f, 0.0f, 0.0f, ed, ed, now, start, now, 1, false);
                ed->mouseDown(down);
                juce::MouseEvent drag(src, end, juce::ModifierKeys(), 1.0f,
                                      0.0f, 0.0f, 0.0f, 0.0f, ed, ed, now, start, now, 1, true);
                ed->mouseDrag(drag);
                ed->mouseUp(drag);
                const float dx = 12.0f / plot.getWidth();
                const auto q1 = ed->pointAt(1);
                const auto q2 = ed->pointAt(2);
                check(std::abs((q1.x - p1.x) - dx) < 0.002f
                      && std::abs((q2.x - p2.x) - dx) < 0.002f
                      && std::abs(q1.y - p1.y) < 1.0e-4f
                      && ed->selectedPoints().size() == 2,
                      "dragging a selected envelope point moves the group",
                      juce::String(q1.x - p1.x, 3) + "/" + juce::String(q2.x - p2.x, 3));
            }

            const int beforeMultiRemove = ed->pointCount();
            check(ed->removePoint() && ed->pointCount() == beforeMultiRemove - 2,
                  "the - removes all selected envelope points",
                  juce::String(ed->pointCount()));

            // the cap keeps the per-sample scan cheap
            for (int i = 0; i < 40; ++i) ed->addPoint();
            check(ed->pointCount() == 32 && !ed->addPoint(), "the point cap is 32",
                  juce::String(ed->pointCount()));

            // the two buttons are in the header and follow the selection
            auto* addB = dynamic_cast<juce::Button*>(findByName(mc, "envPointAddBtn"));
            auto* delB = dynamic_cast<juce::Button*>(findByName(mc, "envPointDelBtn"));
            check(addB != nullptr && delB != nullptr && addB->isVisible() && delB->isVisible()
                  && ed->getLocalBounds().contains(addB->getBounds())
                  && ed->getLocalBounds().contains(delB->getBounds()),
                  "the + and - buttons sit in the editor header");
            check(addB != nullptr && !addB->isEnabled(), "the + is disabled at the cap");
            ed->selectPoint(1);
            check(delB != nullptr && delB->isEnabled() && delB->getParentComponent() == ed,
                  "the - follows the selection");
        }
    }

}

//==============================================================================
// F2/F3 (2026-11-17): the two library manager rows. The buttons, the
// selector text (names and use counts), the rename and replacement modes,
// the enabled states at the caps and the undo step per command.
void upic::runLibraryUiChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
        [&findByName](juce::Component& c, const juce::String& n) -> juce::Component* {
            if (c.getName() == n) return &c;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
            return nullptr;
        };
    auto button = [&findByName] (juce::Component& c, const juce::String& n)
    {
        return dynamic_cast<juce::Button*> (findByName (c, n));
    };
    auto combo = [&findByName] (juce::Component& c, const juce::String& n)
    {
        return dynamic_cast<juce::ComboBox*> (findByName (c, n));
    };
    auto editor = [&findByName] (juce::Component& c, const juce::String& n)
    {
        return dynamic_cast<juce::TextEditor*> (findByName (c, n));
    };
    auto selectItem = [] (juce::ComboBox& box, const juce::String& prefix) -> bool
    {
        for (int i = 0; i < box.getNumItems(); ++i)
            if (box.getItemText (i).startsWith (prefix))
            {
                box.setSelectedId (box.getItemId (i), juce::sendNotificationSync);
                return true;
            }
        return false;
    };

    auto makePiece = [](int waveCount, int envCount) -> juce::var
    {
        upic::PieceModel m;
        for (int i = 0; i < waveCount; ++i)
        {
            upic::Waveform w (10 + i, "Wave " + juce::String (10 + i),
                              upic::paletteColour (i));
            w.makeSine();
            m.waveforms.push_back (w);
        }
        for (int i = 0; i < envCount; ++i)
        {
            upic::Envelope e (20 + i, "Env " + juce::String (20 + i),
                              upic::paletteColour (i + 1));
            e.presetFlat();
            m.envelopes.push_back (e);
        }
        upic::Page pg;
        pg.durationSec = 4.0;
        pg.nextArcId = 3;
        upic::Arc a;
        a.id = 1; a.mode = 0; a.waveformId = 10; a.envelopeId = 20;
        a.pmIndexEnv = 21; a.intensity = 0.8f;
        a.points = { { 0.0, 220.0 }, { 2.0, 440.0 } };
        pg.arcs.push_back (a);
        upic::Arc b;
        b.id = 2; b.mode = 0; b.waveformId = 10; b.envelopeId = 20;
        b.intensity = 0.8f;
        b.points = { { 0.0, 330.0 }, { 2.0, 660.0 } };
        pg.arcs.push_back (b);
        m.pages.push_back (pg);
        return upic::pieceToVar (m);
    };

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);

    auto* waveBox      = combo (mc, "waveEditBox");
    auto* waveNew      = button (mc, "waveNewBtn");
    auto* waveDup      = button (mc, "waveDupBtn");
    auto* waveRename   = button (mc, "waveRenameBtn");
    auto* waveDel      = button (mc, "waveDelBtn");
    auto* waveUnique   = button (mc, "waveUniqueBtn");
    auto* waveNameEd   = editor (mc, "waveRenameEdit");
    auto* waveNameOk   = button (mc, "waveRenameOk");
    auto* waveNameNo   = button (mc, "waveRenameCancel");
    auto* waveReplace  = combo (mc, "waveReplaceBox");
    auto* waveDelOk    = button (mc, "waveDeleteOk");
    auto* waveDelNo    = button (mc, "waveDeleteCancel");

    auto* envBox       = combo (mc, "envEditBox");
    auto* envNew       = button (mc, "envNewBtn");
    auto* envDup       = button (mc, "envDupBtn");
    auto* envRename    = button (mc, "envRenameBtn");
    auto* envDel       = button (mc, "envDelBtn");
    auto* envUnique    = button (mc, "envUniqueBtn");
    auto* envNameEd    = editor (mc, "envRenameEdit");
    auto* envNameOk    = button (mc, "envRenameOk");
    auto* envNameNo    = button (mc, "envRenameCancel");
    auto* envReplace   = combo (mc, "envReplaceBox");
    auto* envDelOk     = button (mc, "envDeleteOk");
    auto* envDelNo     = button (mc, "envDeleteCancel");

    auto* waveLibRow = findByName (mc, "waveLib");
    auto* envLibRow  = findByName (mc, "envLib");

    check (waveBox != nullptr && envBox != nullptr
           && waveNew != nullptr && waveDup != nullptr && waveRename != nullptr
           && waveDel != nullptr && waveUnique != nullptr
           && waveNameEd != nullptr && waveNameOk != nullptr && waveNameNo != nullptr
           && waveReplace != nullptr && waveDelOk != nullptr && waveDelNo != nullptr,
           "library UI: the wavetable manager controls exist");
    check (envNew != nullptr && envDup != nullptr && envRename != nullptr
           && envDel != nullptr && envUnique != nullptr
           && envNameEd != nullptr && envNameOk != nullptr && envNameNo != nullptr
           && envReplace != nullptr && envDelOk != nullptr && envDelNo != nullptr,
           "library UI: the envelope manager controls exist");
    check (waveLibRow != nullptr && envLibRow != nullptr,
           "library UI: the manager rows are in the component tree");
    if (waveBox == nullptr || envBox == nullptr || waveNew == nullptr
        || waveDel == nullptr || waveUnique == nullptr || waveLibRow == nullptr)
        return;

    check (waveLibRow->getBounds().getHeight() > 10
           && waveLibRow->getLocalBounds().contains (waveBox->getBounds()),
           "library UI: the selector sits in the manager row",
           waveLibRow->getBounds().toString() + " / " + waveBox->getBounds().toString());

    const bool loaded = mc.loadFromVar (makePiece (3, 3));
    check (loaded, "library UI: the test piece loads");

    // --- the initial rows -------------------------------------------------
    {
        check (waveBox->getNumItems() == 3 && envBox->getNumItems() == 3,
               "library UI: the selectors list the bank",
               juce::String (waveBox->getNumItems()) + "/"
               + juce::String (envBox->getNumItems()));
        check (waveBox->getText().startsWith ("10: Wave 10")
               && waveBox->getText().contains ("(2 uses)"),
               "library UI: the selector shows the name and the use count",
               waveBox->getText());
        check (waveDel->isEnabled() && waveNew->isEnabled()
               && waveUnique->isEnabled(),
               "library UI: Delete and Make unique follow the selection");
        check (SelfTestAccess::librarySelectedAssetId (mc, upic::UserAssetKind::Wave) == 10
               && SelfTestAccess::librarySelectedAssetId (mc, upic::UserAssetKind::Envelope) == 20,
               "library UI: the managers start on the model's selection");
    }

    // --- New and Duplicate ------------------------------------------------
    {
        const int depth0 = mc.undoDepth();
        waveNew->onClick();
        const int fresh = SelfTestAccess::document (mc).selection().wave;
        check ((int) SelfTestAccess::waveforms (mc).size() == 4 && fresh == 0
               && SelfTestAccess::waveforms (mc)[(size_t) (3)].id == 0,
               "library UI: New adds a wavetable and selects it",
               juce::String ((int) SelfTestAccess::waveforms (mc).size()) + "/" + juce::String (fresh));
        check (mc.undoDepth() == depth0 + 1,
               "library UI: New is one undo step");
        check (waveBox->getNumItems() == 4
               && waveBox->getText().startsWith ("0:")
               && waveBox->getText().contains ("(0 uses)"),
               "library UI: the new wavetable is in the selector, unused",
               waveBox->getText());
        check (! waveUnique->isEnabled(),
               "library UI: Make unique is disabled for an unused wavetable");

        const int depth1 = mc.undoDepth();
        waveDup->onClick();
        const int dup = SelfTestAccess::document (mc).selection().wave;
        check ((int) SelfTestAccess::waveforms (mc).size() == 5 && dup != fresh
               && mc.undoDepth() == depth1 + 1,
               "library UI: Duplicate adds one wavetable in one undo step",
               juce::String ((int) SelfTestAccess::waveforms (mc).size()) + "/" + juce::String (dup));
        check (waveBox->getText().contains ("copy"),
               "library UI: the duplicate's name says it is a copy",
               waveBox->getText());
    }

    // --- Rename -----------------------------------------------------------
    {
        waveRename->onClick();
        check (SelfTestAccess::libraryIsRenameMode (mc, upic::UserAssetKind::Wave)
               && waveNameEd->isVisible() && waveNameOk->isVisible()
               && ! waveBox->isVisible() && ! waveNew->isVisible(),
               "library UI: Rename switches the row to the name editor");
        const int depth0 = mc.undoDepth();
        const int count0 = (int) SelfTestAccess::waveforms (mc).size();

        waveNameEd->setText ("   ", false);
        waveNameOk->onClick();
        check (SelfTestAccess::libraryIsRenameMode (mc, upic::UserAssetKind::Wave)
               && (int) SelfTestAccess::waveforms (mc).size() == count0
               && mc.undoDepth() == depth0
               && SelfTestAccess::flashMessage (mc).isNotEmpty(),
               "library UI: an empty name keeps the editor open and explains",
               SelfTestAccess::flashMessage (mc));

        waveNameEd->setText ("Wave 11", false);
        waveNameOk->onClick();
        check (SelfTestAccess::libraryIsRenameMode (mc, upic::UserAssetKind::Wave)
               && mc.undoDepth() == depth0
               && SelfTestAccess::flashMessage (mc).containsIgnoreCase ("already"),
               "library UI: a duplicate name keeps the editor open",
               SelfTestAccess::flashMessage (mc));

        waveNameEd->setText ("  Lead  ", false);
        waveNameOk->onClick();
        check (! SelfTestAccess::libraryIsRenameMode (mc, upic::UserAssetKind::Wave)
               && waveBox->isVisible() && ! waveNameEd->isVisible()
               && mc.undoDepth() == depth0 + 1,
               "library UI: a valid rename ends the mode in one undo step");
        bool namedLead = false;
        for (int i = 0; i < (int) SelfTestAccess::waveforms (mc).size(); ++i)
            if (SelfTestAccess::waveforms (mc)[(size_t) (i)].name == "Lead") namedLead = true;
        check (namedLead, "library UI: the new name reaches the model");

        waveRename->onClick();
        waveNameEd->setText ("Nope", false);
        waveNameNo->onClick();
        check (! SelfTestAccess::libraryIsRenameMode (mc, upic::UserAssetKind::Wave)
               && waveBox->isVisible()
               && mc.undoDepth() == depth0 + 1,
               "library UI: Cancel leaves the name and the undo stack alone");
    }

    // --- Delete an unused wavetable: no replacement asked -----------------
    {
        const int count0 = (int) SelfTestAccess::waveforms (mc).size();
        const int depth0 = mc.undoDepth();
        waveDel->onClick();
        check (! SelfTestAccess::libraryIsDeleteMode (mc, upic::UserAssetKind::Wave)
               && (int) SelfTestAccess::waveforms (mc).size() == count0 - 1
               && mc.undoDepth() == depth0 + 1,
               "library UI: Delete of an unused wavetable needs no replacement",
               juce::String ((int) SelfTestAccess::waveforms (mc).size()) + "/"
               + juce::String (mc.undoDepth()));
    }

    // --- Delete a used wavetable: the replacement picker ------------------
    {
        check (selectItem (*waveBox, "10:"),
               "library UI: the used wavetable is selectable");
        check (SelfTestAccess::document (mc).selection().wave == 10
               && SelfTestAccess::librarySelectedAssetId (mc, upic::UserAssetKind::Wave) == 10,
               "library UI: the selector reaches the model and the manager",
               juce::String (SelfTestAccess::document (mc).selection().wave) + "/"
               + juce::String (SelfTestAccess::librarySelectedAssetId (mc, upic::UserAssetKind::Wave)));

        const int depth0 = mc.undoDepth();
        const int count0 = (int) SelfTestAccess::waveforms (mc).size();
        waveDel->onClick();
        check (SelfTestAccess::libraryIsDeleteMode (mc, upic::UserAssetKind::Wave)
               && waveReplace->isVisible() && waveDelOk->isVisible()
               && ! waveBox->isVisible() && ! waveDel->isVisible(),
               "library UI: Delete of a used wavetable asks for a replacement");
        check (waveReplace->getNumItems() == count0 - 1,
               "library UI: the picker excludes the wavetable being deleted",
               juce::String (waveReplace->getNumItems()) + " of "
               + juce::String (count0));
        check (selectItem (*waveReplace, "11:"),
               "library UI: a replacement can be chosen");

        waveDelOk->onClick();
        check (! SelfTestAccess::libraryIsDeleteMode (mc, upic::UserAssetKind::Wave)
               && (int) SelfTestAccess::waveforms (mc).size() == count0 - 1
               && mc.undoDepth() == depth0 + 1,
               "library UI: the replacement delete is one undo step");
        check (upic::selftest::arcWaveformId (mc, 1) == 11
               && upic::selftest::arcWaveformId (mc, 2) == 11
               && SelfTestAccess::document (mc).selection().wave == 11,
               "library UI: the arcs and the selection follow the replacement",
               juce::String (upic::selftest::arcWaveformId (mc, 1)) + "/"
               + juce::String (SelfTestAccess::document (mc).selection().wave));
        check (waveBox->getText().startsWith ("11:")
               && waveBox->getText().contains ("(2 uses)"),
               "library UI: the selector follows the replacement and its uses",
               waveBox->getText());
    }

    // --- Cancel a delete --------------------------------------------------
    {
        const int count0 = (int) SelfTestAccess::waveforms (mc).size();
        const int depth0 = mc.undoDepth();
        waveDel->onClick();
        check (SelfTestAccess::libraryIsDeleteMode (mc, upic::UserAssetKind::Wave),
               "library UI: the delete mode is open before the cancel");
        waveDelNo->onClick();
        check (! SelfTestAccess::libraryIsDeleteMode (mc, upic::UserAssetKind::Wave)
               && (int) SelfTestAccess::waveforms (mc).size() == count0
               && mc.undoDepth() == depth0,
               "library UI: Cancel leaves the bank and the undo stack alone");
    }

    // --- the envelope manager: New, Rename, Delete -----------------------
    {
        const int depth0 = mc.undoDepth();
        envNew->onClick();
        const int fresh = SelfTestAccess::document (mc).selection().envelope;
        check ((int) SelfTestAccess::envelopes (mc).size() == 4 && fresh == 0
               && mc.undoDepth() == depth0 + 1,
               "library UI: New adds an envelope and selects it",
               juce::String ((int) SelfTestAccess::envelopes (mc).size()) + "/" + juce::String (fresh));
        check (envBox->getText().startsWith ("0:")
               && envBox->getText().contains ("(0 uses)")
               && ! envUnique->isEnabled(),
               "library UI: the new envelope is unused",
               envBox->getText());

        envRename->onClick();
        envNameEd->setText ("Shape", false);
        envNameOk->onClick();
        bool named = false;
        for (int i = 0; i < (int) SelfTestAccess::envelopes (mc).size(); ++i)
            if (SelfTestAccess::envelopes (mc)[(size_t) (i)].name == "Shape") named = true;
        check (! SelfTestAccess::libraryIsRenameMode (mc, upic::UserAssetKind::Envelope) && named,
               "library UI: the envelope rename reaches the model");
        check (envNameNo->isVisible() == false,
               "library UI: the envelope rename row is back to the selector");

        check (selectItem (*envBox, "20:"),
               "library UI: the used envelope is selectable");
        const int depth1 = mc.undoDepth();
        const int count1 = (int) SelfTestAccess::envelopes (mc).size();
        envDel->onClick();
        check (SelfTestAccess::libraryIsDeleteMode (mc, upic::UserAssetKind::Envelope) && envReplace->isVisible(),
               "library UI: Delete of a used envelope asks for a replacement");
        check (selectItem (*envReplace, "22:"),
               "library UI: an envelope replacement can be chosen");
        envDelOk->onClick();
        check (! SelfTestAccess::libraryIsDeleteMode (mc, upic::UserAssetKind::Envelope)
               && (int) SelfTestAccess::envelopes (mc).size() == count1 - 1
               && mc.undoDepth() == depth1 + 1,
               "library UI: the envelope replacement delete is one undo step");
        check (upic::selftest::arcEnvelopeId (mc, 1) == 22
               && upic::selftest::arcEnvelopeId (mc, 2) == 22
               && upic::selftest::arcPmIndexEnv (mc, 1) == 21,
               "library UI: the amp references move and the PM reference stays");
        check (SelfTestAccess::document (mc).selection().envelope == 22
               && envBox->getText().startsWith ("22:"),
               "library UI: the envelope selector follows the replacement",
               envBox->getText());
    }

    // --- the last asset: Delete is disabled ------------------------------
    {
        const bool oneLoaded = mc.loadFromVar (makePiece (1, 1));
        check (oneLoaded && (int) SelfTestAccess::waveforms (mc).size() == 1
               && (int) SelfTestAccess::envelopes (mc).size() == 1,
               "library UI: the one-asset piece loads");
        check (! waveDel->isEnabled() && ! envDel->isEnabled(),
               "library UI: the last wavetable and envelope cannot be deleted");
        const int depth0 = mc.undoDepth();
        waveDel->onClick();
        envDel->onClick();
        check ((int) SelfTestAccess::waveforms (mc).size() == 1 && (int) SelfTestAccess::envelopes (mc).size() == 1
               && mc.undoDepth() == depth0,
               "library UI: the disabled delete buttons do nothing");
    }

    // --- undo restores the manager row -----------------------------------
    {
        const bool threeLoaded = mc.loadFromVar (makePiece (3, 3));
        check (threeLoaded && waveBox->getNumItems() == 3,
               "library UI: the three-asset piece reloads");
        const int depth0 = mc.undoDepth();
        waveNew->onClick();
        check ((int) SelfTestAccess::waveforms (mc).size() == 4
               && waveBox->getNumItems() == 4,
               "library UI: New grows the row");
        mc.undo();
        check ((int) SelfTestAccess::waveforms (mc).size() == 3
               && waveBox->getNumItems() == 3
               && SelfTestAccess::document (mc).selection().wave == 10,
               "library UI: undo rebuilds the row and its selection",
               juce::String (waveBox->getNumItems()) + "/"
               + juce::String (SelfTestAccess::document (mc).selection().wave));
        check (mc.undoDepth() == depth0,
               "library UI: undo removes the step");
    }
}

//==============================================================================
// F5 (2026-11-17): the collapsible toolbar groups, the permanent strip and
// the session-settings round trip.
void upic::runInterfaceChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
        [&findByName] (juce::Component& c, const juce::String& n) -> juce::Component* {
            if (c.getName() == n) return &c;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
            return nullptr;
        };

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);

    auto find = [&] (const juce::String& n) { return findByName (mc, n); };
    auto button = [&] (const juce::String& n)
    {
        return dynamic_cast<juce::Button*> (find (n));
    };

    // --- the disclosure toggle changes the layout ------------------------
    {
        auto* inten = find ("intenSlider");       // the levels group's first
        auto* dur = find ("durSlider");           // a secondary control
        auto* fold = button ("levelsFoldBtn");
        check (inten != nullptr && dur != nullptr && fold != nullptr,
               "F5 the levels group has its controls and its disclosure toggle",
               juce::String (inten != nullptr ? "inten " : "inten=null ")
               + (dur != nullptr ? "dur " : "dur=null ")
               + (fold != nullptr ? "fold " : "fold=null "));

        // the disclosure is a labelled toggle (the reference archive's
        // "Scrub settings" pattern): the caption is the group's name
        auto* foldToggle = dynamic_cast<juce::ToggleButton*> (fold);
        check (foldToggle != nullptr
               && foldToggle->getButtonText() == MainComponent::groupCaption ("levels"),
               "F5 the disclosure toggle is labelled with the group's name",
               foldToggle != nullptr ? foldToggle->getButtonText() : juce::String ("not a toggle"));

        const int rowsExpanded = SelfTestAccess::toolbarRowCount (mc);
        check (inten != nullptr && dur != nullptr && fold != nullptr
               && inten->isVisible() && dur->isVisible() && fold->isVisible(),
               "F5 expanded shows the whole group");

        // collapsed: the group's controls go, the labelled toggle stays
        if (fold != nullptr) fold->onClick();
        const int rowsCollapsed = SelfTestAccess::toolbarRowCount (mc);
        check (mc.groupLevelFor ("levels") == MainComponent::GroupLevel::collapsed,
               "F5 the disclosure toggle collapses the group");
        check (inten != nullptr && ! inten->isVisible()
               && dur != nullptr && ! dur->isVisible()
               && fold != nullptr && fold->isVisible(),
               "F5 collapsed hides the group's controls and keeps the toggle");
        check (rowsCollapsed <= rowsExpanded,
               "F5 collapsed does not grow the toolbar",
               juce::String (rowsCollapsed) + " vs " + juce::String (rowsExpanded));

        // and the same toggle brings the group back
        if (fold != nullptr) fold->onClick();
        check (mc.groupLevelFor ("levels") == MainComponent::GroupLevel::expanded
               && inten != nullptr && inten->isVisible()
               && dur != nullptr && dur->isVisible()
               && fold != nullptr && fold->isVisible(),
               "F5 the disclosure toggle expands the group again");
        check (SelfTestAccess::toolbarRowCount (mc) == rowsExpanded,
               "F5 expanding returns the previous height",
               juce::String (SelfTestAccess::toolbarRowCount (mc)) + " vs "
               + juce::String (rowsExpanded));

        auto* restore = button ("restoreGroupsBtn");
        check (restore != nullptr && restore->isVisible(),
               "F5 Restore is in the permanent strip");
        if (restore != nullptr) restore->onClick();
        check (mc.groupLevelFor ("levels") == MainComponent::GroupLevel::expanded
               && inten != nullptr && inten->isVisible()
               && dur != nullptr && dur->isVisible()
               && fold != nullptr && fold->isVisible(),
               "F5 Restore expands every group again");
        check (SelfTestAccess::toolbarRowCount (mc) == rowsExpanded,
               "F5 restoring returns the previous height",
               juce::String (SelfTestAccess::toolbarRowCount (mc)) + " vs "
               + juce::String (rowsExpanded));
    }

    // --- the permanent strip survives every level and the minimum size ---
    {
        const char* names[] = { "transport", "pages", "drawing", "tempo", "clock", "voice",
                                "levels", "pitch", "material", "sieve", "magnets", "page",
                                "tools", "scrub", "drag", "status" };
        for (auto* n : names)
            mc.setGroupLevel (n, MainComponent::GroupLevel::collapsed);

        auto stripOk = [&] (juce::String& detail) -> bool
        {
            const auto strip = SelfTestAccess::permanentStripBounds (mc);
            bool ok = ! strip.isEmpty();
            for (auto* n : { "File", "Play", "Stop", "undoBtn", "cutBtn",
                             "settingsBtn", "clearBtn", "restoreGroupsBtn" })
            {
                auto* c = find (n);
                if (c == nullptr || ! c->isVisible() || ! strip.contains (c->getBounds()))
                {
                    ok = false;
                    detail << n << "="
                           << (c != nullptr ? c->getBounds().toString() : juce::String ("null"))
                           << "  ";
                }
            }
            return ok;
        };

        juce::String d1;
        const bool ok1 = stripOk (d1);
        check (ok1, "F5 the permanent strip keeps its controls with every group collapsed", d1);

        mc.setSize (460, 360);  // the app's minimum window
        juce::String d2;
        const bool ok2 = stripOk (d2);
        check (ok2, "F5 the permanent strip keeps its controls at the minimum window", d2);

        mc.setSize (1280, 800);
        mc.restoreAllGroups();
        check (mc.groupLevelFor ("levels") == MainComponent::GroupLevel::expanded,
               "F5 Restore after a narrow layout brings the groups back");
    }

    // --- the session settings round trip --------------------------------
    {
        mc.restoreAllGroups();
        mc.setGroupLevel ("scrub", MainComponent::GroupLevel::collapsed);
        mc.setGroupLevel ("page", MainComponent::GroupLevel::collapsed);
        const auto v = mc.sessionSettingsToVar();
        mc.restoreAllGroups();
        check (mc.groupLevelFor ("scrub") == MainComponent::GroupLevel::expanded,
               "F5 Restore clears the disclosure state before the round trip");
        mc.sessionSettingsFromVar (v);
        check (mc.groupLevelFor ("scrub") == MainComponent::GroupLevel::collapsed
               && mc.groupLevelFor ("page") == MainComponent::GroupLevel::collapsed,
               "F5 the disclosure state survives a session-settings round trip");
        check (v.hasProperty ("showWaveEd") && v.hasProperty ("showHints"),
               "F5 the session settings carry the view toggles too");

        // the old three-level fold (hidden = 2) is read as "collapsed"
        juce::var old = juce::JSON::parse ("{\"groups\":{\"scrub\":2,\"levels\":1}}");
        mc.sessionSettingsFromVar (old);
        check (mc.groupLevelFor ("scrub") == MainComponent::GroupLevel::collapsed
               && mc.groupLevelFor ("levels") == MainComponent::GroupLevel::collapsed,
               "F5 the old fold levels load as collapsed");
        mc.restoreAllGroups();
    }

    // --- the piece format is untouched ----------------------------------
    {
        mc.restoreAllGroups();
        const auto pieceBefore = mc.pieceToVar();
        const auto before = juce::JSON::toString (pieceBefore);
        mc.setGroupLevel ("scrub", MainComponent::GroupLevel::collapsed);
        const auto pieceAfter = mc.pieceToVar();
        const auto after = juce::JSON::toString (pieceAfter);
        juce::String detail;
        if (before != after)
        {
            int i = 0;
            while (i < before.length() && i < after.length() && before[i] == after[i]) ++i;
            detail << "first diff at " << i << ": "
                   << before.substring (juce::jmax (0, i - 40), i + 80) << " VS "
                   << after.substring (juce::jmax (0, i - 40), i + 80);
        }
        check (before == after, "F5 the disclosure state does not enter the piece JSON", detail);
        check (! mc.pieceToVar().hasProperty ("groups")
               && ! mc.pieceToVar().hasProperty ("session"),
               "F5 the piece JSON has no session fields");
    }

    // --- v1.34.4: the Voice section's Duplicate and Select all ------------
    // The canvas context menu's arc commands are buttons too, beside the
    // New / Assign row.
    {
        auto* dup = button ("dupArcBtn");
        auto* sel = button ("selectAllBtn");
        check (dup != nullptr && sel != nullptr
               && dup->isVisible() && sel->isVisible(),
               "v1.34.4 the Voice section carries Duplicate and Select all");

        // a piece with two arcs: Select all picks both, Duplicate copies
        // the selection
        upic::PieceModel m;
        {
            upic::Waveform w (10, "Wave 10", upic::paletteColour (0));
            w.makeSine();
            m.waveforms.push_back (w);
            upic::Envelope e (20, "Env 20", upic::paletteColour (1));
            e.presetFlat();
            m.envelopes.push_back (e);
        }
        upic::Page pg;
        pg.durationSec = 4.0;
        pg.nextArcId = 3;
        for (int i = 1; i <= 2; ++i)
        {
            upic::Arc a;
            a.id = i; a.mode = 0; a.waveformId = 10; a.envelopeId = 20;
            a.intensity = 0.8f;
            a.points = { { 0.0, 220.0 + 110.0 * (double) i },
                         { 2.0, 440.0 + 220.0 * (double) i } };
            pg.arcs.push_back (a);
        }
        m.pages.push_back (pg);

        if (mc.loadFromVar (upic::pieceToVar (m)))
        {
            SelfTestAccess::selectArcs (mc, { 1 });
            const int arcsBefore = (int) HostTestAccess::page (mc).arcs.size();
            if (sel != nullptr) sel->onClick();
            check (arcsBefore == 2 && SelfTestAccess::selectedArcCount (mc) == arcsBefore,
                   "v1.34.4 the Voice Select all button selects every arc",
                   juce::String (SelfTestAccess::selectedArcCount (mc)) + " of "
                     + juce::String (arcsBefore));
            // Duplicate copies the selection - one arc selected, one copy
            SelfTestAccess::selectArcs (mc, { 1 });
            if (dup != nullptr) dup->onClick();
            check ((int) HostTestAccess::page (mc).arcs.size() == arcsBefore + 1,
                   "v1.34.4 the Voice Duplicate button copies the selection",
                   juce::String ((int) HostTestAccess::page (mc).arcs.size()) + " vs "
                     + juce::String (arcsBefore));
        }
    }

    // --- audit M3: every toolbar card has a rank, and the status card is
    //     the last one --------------------------------------------------
    // The card order is a rank table. A card that is not in the table sorts
    // AFTER the status line (an unknown name's rank is the table's length),
    // so the cards WP2/WP4/WP5/WP6 added - without a rank - pushed the status
    // card out of its place.
    {
        static const char* const expected[] = {
            "transport", "seq", "pages", "drawing", "voice", "amp", "mod", "ch",
            "sieve", "tools", "tempo", "accel", "levels", "material", "magnets",
            "scrub", "drag", "pitch", "grains", "page", "clock", "status"
        };

        juce::String detail;
        int previous = -1;
        bool ok = true;
        for (auto* name : expected)
        {
            const int idx = SelfTestAccess::toolbarCardIndexForGroup (mc, name);
            if (idx < 0)
            {
                ok = false;
                detail << name << " missing  ";
                continue;
            }
            if (idx <= previous)
            {
                ok = false;
                detail << name << " at " << idx << " (after " << previous << ")  ";
            }
            previous = idx;
        }
        check (ok, "M3 every toolbar card is in the rank table's order", detail);

        // the status line is the flexible card that fills the last row: it
        // has to be the last of the flow cards
        int lastIdx = -1;
        juce::String lastName;
        for (auto* name : expected)
        {
            const int idx = SelfTestAccess::toolbarCardIndexForGroup (mc, name);
            if (idx > lastIdx) { lastIdx = idx; lastName = name; }
        }
        check (lastName == "status",
               "M3 the status card is the last one",
               lastName + " at " + juce::String (lastIdx)
                 + ", status at "
                 + juce::String (SelfTestAccess::toolbarCardIndexForGroup (mc, "status")));
    }
}

//==============================================================================
// F4 (2026-11-17): the focus views.
//
// A focus view maximises one panel. The permanent strip stays, the other
// panels and the groups go, and leaving the focus restores the geometry,
// the scroll positions and the zoom levels exactly.
void upic::runFocusChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    std::function<juce::Component*(juce::Component&, const juce::String&)> findByNameF4 =
        [&findByNameF4] (juce::Component& c, const juce::String& n) -> juce::Component* {
            if (c.getName() == n) return &c;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                if (auto* r = findByNameF4 (*c.getChildComponent (i), n)) return r;
            return nullptr;
        };

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    mc.prepareToPlay (512, 44100.0);

    auto find = [&] (const juce::String& n) { return findByNameF4 (mc, n); };

    // The selftest shell is not on the desktop, so its own visibility flag
    // is not part of the check; every parent below it is.
    auto isShown = [&mc] (const juce::Component& c)
    {
        for (auto* p = &c; p != nullptr && p != &mc; p = p->getParentComponent())
            if (! p->isVisible()) return false;
        return true;
    };

    std::function<juce::Button*(juce::Component&, const juce::String&)> findButton =
        [&findButton] (juce::Component& c, const juce::String& text) -> juce::Button* {
            if (auto* b = dynamic_cast<juce::Button*> (&c))
                if (b->getButtonText() == text) return b;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                if (auto* r = findButton (*c.getChildComponent (i), text)) return r;
            return nullptr;
        };

    std::function<juce::ToggleButton*(juce::Component&)> visibleToggle =
        [&visibleToggle, &isShown] (juce::Component& c) -> juce::ToggleButton* {
            if (auto* toggleButton = dynamic_cast<juce::ToggleButton*> (&c))
                if (isShown (*toggleButton)) return toggleButton;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                if (auto* r = visibleToggle (*c.getChildComponent (i))) return r;
            return nullptr;
        };

    auto groupJson = [&mc]
    {
        return juce::JSON::toString (mc.sessionSettingsToVar()
                                        .getProperty ("groups", juce::var()));
    };

    auto hasGroupCard = [&mc]
    {
        for (auto* n : { "transport", "pages", "levels", "status" })
            if (SelfTestAccess::toolbarCardIndexForGroup (mc, n) >= 0)
                return true;
        return false;
    };

    auto* score = find ("score");
    auto* scoreEd = dynamic_cast<ScoreEditor*> (score);
    auto* waveEd = find ("waveEd");
    auto* envEd = find ("envEd");
    auto* focusBtn = dynamic_cast<juce::Button*> (find ("scoreFocusBtn"));
    auto* restore = find ("restoreGroupsBtn");
    auto* inten = find ("intenSlider");

    check (score != nullptr && waveEd != nullptr && envEd != nullptr
           && focusBtn != nullptr && restore != nullptr && scoreEd != nullptr,
           "F4 the panels and their focus buttons are there");

    if (score == nullptr || waveEd == nullptr || envEd == nullptr
        || focusBtn == nullptr || restore == nullptr || scoreEd == nullptr)
        return;

    // one group is collapsed before the focus: leaving the focus must put
    // the user's own fold back, not the focus's temporary one
    mc.setGroupLevel ("scrub", MainComponent::GroupLevel::collapsed);
    const auto groupsBefore = groupJson();

    auto checkFocusTree = [&] (const juce::String& mode)
    {
        auto* toggle = visibleToggle (mc);
        check (toggle == nullptr,
               juce::String ("P1 no checkbox is visible in ") + mode + " focus",
               toggle != nullptr ? toggle->getName() + " / " + toggle->getButtonText()
                                 : juce::String ("none"));
        check (! hasGroupCard(),
               juce::String ("P1 no group card is visible in ") + mode + " focus");
        auto* restoreC = find ("restoreGroupsBtn");
        auto* workspace = find ("workspaceBtn");
        auto* arcs = find ("arcListBtn");
        check (restoreC != nullptr && ! isShown (*restoreC),
               juce::String ("P1 Restore is hidden in ") + mode + " focus");
        check (workspace != nullptr && ! isShown (*workspace),
               juce::String ("P1 the workspace toggle is hidden in ") + mode + " focus");
        check (arcs != nullptr && ! isShown (*arcs),
               juce::String ("P1 the arc-list toggle is hidden in ") + mode + " focus");
        check (groupJson() == groupsBefore,
               juce::String ("P1 ") + mode + " focus does not touch the fold levels",
               groupJson());
    };

    // the geometry and the view state before the focus
    const auto scoreBefore = score->getBounds();
    const auto waveBefore = waveEd->getBounds();
    const auto envBefore = envEd->getBounds();
    scoreEd->zoomIn();
    scoreEd->zoomIn();
    scoreEd->fitSelection();
    const double zoomBefore = scoreEd->getTimeZoom();
    const double offsetBefore = scoreEd->getTimeOffset();
    const double freqZoomBefore = scoreEd->getFreqZoom();
    const double freqOffsetBefore = scoreEd->getFreqOffset();

    // --- into the focus ---
    focusBtn->onClick();
    check (SelfTestAccess::focusedPanel (mc) == MainComponent::FocusPanel::score,
           "F4 the score focus is on");
    check (focusBtn->getButtonText() == "Exit",
           "F4 the focus button says Exit while the focus is on",
           focusBtn->getButtonText());
    check (score->isVisible() && score->getHeight() > scoreBefore.getHeight()
           && score->getWidth() >= scoreBefore.getWidth(),
           "F4 the score takes the space of the other panels",
           score->getBounds().toString() + " vs " + scoreBefore.toString());
    check (! waveEd->isVisible() && ! envEd->isVisible(),
           "F4 the other editors go while the score is focused");
    check (inten != nullptr && ! inten->isVisible(),
           "F4 the toolbar groups go while a panel is focused");

    // P1: score focus keeps the live view controls (material tabs, Hints)
    // and drops the dead ones (Wave, Env, Arcs, Workspace).
    {
        auto* hints = findButton (mc, "Hints");
        auto* waveTog = findButton (mc, "Wave");
        auto* envTog = findButton (mc, "Env");
        auto* matOsc = findButton (mc, "Osc");
        auto* matSample = findButton (mc, "Sample");
        auto* matLive = findButton (mc, "Live");
        auto* matPm = findButton (mc, "PM");
        auto* matBank = findButton (mc, "Bank");
        check (hints != nullptr && isShown (*hints),
               "P1 score focus keeps Hints");
        check (waveTog != nullptr && ! isShown (*waveTog)
               && envTog != nullptr && ! isShown (*envTog),
               "P1 score focus hides Wave and Env");
        // U9h-c: the row says "the material tabs", so it shows the strip's five.
        // A focus that dropped the bank's button would leave the layer reachable
        // only by a click that is no longer on the screen.
        check (matOsc != nullptr && isShown (*matOsc)
               && matSample != nullptr && isShown (*matSample)
               && matLive != nullptr && isShown (*matLive)
               && matPm != nullptr && isShown (*matPm)
               && matBank != nullptr && isShown (*matBank),
               "P1 score focus keeps the material tabs");
        check (SelfTestAccess::viewBarVisible (mc),
               "P1 score focus keeps the view bar");
    }
    checkFocusTree ("score");

    // the permanent strip stays - it is what the focus keeps
    {
        const auto strip = SelfTestAccess::permanentStripBounds (mc);
        bool ok = ! strip.isEmpty();
        juce::String detail;
        for (auto* n : { "File", "Play", "Stop", "undoBtn", "cutBtn" })
        {
            auto* c = find (n);
            if (c == nullptr || ! c->isVisible() || ! strip.contains (c->getBounds()))
            {
                ok = false;
                detail << n << "="
                       << (c != nullptr ? c->getBounds().toString() : juce::String ("null"))
                       << "  ";
            }
        }
        check (ok, "F4 the permanent strip stays while a panel is focused", detail);
        check (restore != nullptr && ! isShown (*restore),
               "P1 Restore is hidden with the groups in a focus view");
    }

    // the transport still works while focused
    SelfTestAccess::clickPlay (mc);
    check (SelfTestAccess::isPlaying (mc), "F4 the transport works while a panel is focused");
    SelfTestAccess::clickStop (mc);

    // the view state is untouched by the focus
    check (upic::exactlyEqual (scoreEd->getTimeZoom(), zoomBefore)
           && upic::exactlyEqual (scoreEd->getTimeOffset(), offsetBefore)
           && upic::exactlyEqual (scoreEd->getFreqZoom(), freqZoomBefore)
           && upic::exactlyEqual (scoreEd->getFreqOffset(), freqOffsetBefore),
           "F4 the zoom and the scroll positions survive the focus",
           juce::String (scoreEd->getTimeZoom(), 4) + "/" + juce::String (scoreEd->getTimeOffset(), 4));

    // --- out of the focus ---
    focusBtn->onClick();
    check (SelfTestAccess::focusedPanel (mc) == MainComponent::FocusPanel::none,
           "F4 the focus is off again");
    check (focusBtn->getButtonText() == "Focus",
           "F4 the focus button says Focus again");
    check (score->getBounds() == scoreBefore
           && waveEd->getBounds() == waveBefore
           && envEd->getBounds() == envBefore,
           "F4 leaving the focus restores the exact geometry",
           score->getBounds().toString() + " vs " + scoreBefore.toString()
           + " / " + waveEd->getBounds().toString() + " vs " + waveBefore.toString());
    check (upic::exactlyEqual (scoreEd->getTimeZoom(), zoomBefore)
           && upic::exactlyEqual (scoreEd->getTimeOffset(), offsetBefore),
           "F4 leaving the focus restores the zoom and the scroll");
    check (waveEd->isVisible() && envEd->isVisible()
           && (inten == nullptr || inten->isVisible()),
           "F4 leaving the focus brings the panels and the groups back");
    check (groupJson() == groupsBefore
           && mc.groupLevelFor ("scrub") == MainComponent::GroupLevel::collapsed,
           "P1 leaving the focus restores the user's own fold",
           groupJson());

    // the other two panels have a focus too
    for (auto* n : { "waveFocusBtn", "envFocusBtn" })
    {
        auto* b = dynamic_cast<juce::Button*> (find (n));
        if (b == nullptr) { check (false, juce::String("F4 the ") + n + " is there"); continue; }
        b->onClick();
        const bool focused = SelfTestAccess::focusActive (mc);
        checkFocusTree (n);
        b->onClick();
        check (focused && ! SelfTestAccess::focusActive (mc),
               juce::String("F4 the ") + n + " enters and leaves its focus");
        check (groupJson() == groupsBefore,
               juce::String("P1 leaving the ") + n + " restores the user's own fold");
    }

    // P1: every supported size keeps the Exit and hides every checkbox and
    // group card, in every focus mode.
    {
        const juce::Point<int> sizes[] = { { 460, 360 }, { 700, 900 },
                                           { 1280, 800 }, { 1600, 1000 } };
        for (const auto& size : sizes)
        {
            mc.setSize (size.x, size.y);
            for (auto panel : { MainComponent::FocusPanel::score,
                                MainComponent::FocusPanel::wave,
                                MainComponent::FocusPanel::env })
            {
                mc.setFocusedPanel (panel);
                const auto at = juce::String (size.x) + "x" + juce::String (size.y);
                auto* exit = find (panel == MainComponent::FocusPanel::score
                                       ? "scoreFocusBtn"
                                       : panel == MainComponent::FocusPanel::wave
                                             ? "waveFocusBtn" : "envFocusBtn");
                check (exit != nullptr && isShown (*exit)
                       && mc.getLocalBounds().contains (exit->getBounds()),
                       "P1 the focus Exit is visible at " + at + " size",
                       exit != nullptr ? exit->getBounds().toString()
                                       : juce::String ("missing"));
                auto* toggle = visibleToggle (mc);
                check (toggle == nullptr,
                       "P1 no checkbox is visible at " + at + " size",
                       toggle != nullptr ? toggle->getName() : juce::String ("none"));
                check (! hasGroupCard(),
                       "P1 no group card is visible at " + at + " size");
            }
            mc.setFocusedPanel (MainComponent::FocusPanel::none);
        }
        mc.setSize (1280, 800);
    }

    // P1: a workspace that was open before the focus waits, and comes back
    // with the same canvas bounds when the focus ends.
    {
        mc.setSize (1280, 800);
        if (auto* add = dynamic_cast<juce::Button*> (find ("pageAddBtn")))
            add->onClick();
        const bool opened = mc.setWorkspaceOpen (true);
        auto* c1 = SelfTestAccess::workspaceCanvas (mc, 1);
        check (opened && SelfTestAccess::workspaceOpen (mc) && c1 != nullptr,
               "P1 the workspace opens for the focus test");
        const auto scoreNormal = SelfTestAccess::scoreBounds (mc);
        const auto c1Bounds = c1 != nullptr ? c1->getBounds() : juce::Rectangle<int>();
        for (auto panel : { MainComponent::FocusPanel::score,
                            MainComponent::FocusPanel::wave,
                            MainComponent::FocusPanel::env })
        {
            mc.setFocusedPanel (panel);
            check (SelfTestAccess::workspaceOpen (mc)
                   && ! SelfTestAccess::workspaceSplitterVisible (mc)
                   && c1 != nullptr && ! c1->isVisible(),
                   "P1 a focus hides the workspace surfaces");
            mc.setFocusedPanel (MainComponent::FocusPanel::none);
            check (SelfTestAccess::workspaceOpen (mc)
                   && SelfTestAccess::workspaceSplitterVisible (mc)
                   && c1 != nullptr && c1->isVisible()
                   && c1->getBounds() == c1Bounds
                   && SelfTestAccess::scoreBounds (mc) == scoreNormal,
                   "P1 leaving the focus restores the workspace");
        }
        mc.setWorkspaceOpen (false);
        mc.restoreAllGroups();
    }

    // P1: Escape is the safety exit, after the editors' own cancel paths.
    //
    // P5: the hints drawer is an overlay too, and an open overlay owns the
    // key (the rule P1 already follows for the modal cards): the first
    // Escape closes the drawer, the second leaves the focus.
    {
        mc.setFocusedPanel (MainComponent::FocusPanel::score);
        mc.grabKeyboardFocus();
        check (SelfTestAccess::hintsDrawerVisible (mc),
               "P5 the score focus gives the hints their drawer");
        check (mc.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey))
               && ! SelfTestAccess::hintsDrawerVisible (mc)
               && SelfTestAccess::focusActive (mc),
               "P5 Escape closes the hints drawer, and the focus waits");
        check (mc.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey))
               && ! SelfTestAccess::focusActive (mc),
               "P1 Escape leaves the focus view");
        // the drawer closed the hints - the state the suite started with
        SelfTestAccess::setShowHints (mc, true);
    }

    // the focus is session state, never piece state
    {
        const auto pieceBefore = juce::JSON::toString (mc.pieceToVar());
        mc.setFocusedPanel (MainComponent::FocusPanel::score);
        const auto pieceAfter = juce::JSON::toString (mc.pieceToVar());
        mc.setFocusedPanel (MainComponent::FocusPanel::none);
        check (pieceBefore == pieceAfter,
               "F4 the focus view does not enter the piece JSON");
    }
}

//==============================================================================
// F6 (2026-11-17): the view commands, the Fine drawing mode, the live
// readout and the numeric edit.
void upic::runViewChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the view commands (a score editor on a page) ---------------------
    {
        auto waves = upic::defaultWaveforms();
        double ph = 0.0;
        juce::CriticalSection lock;
        upic::Page pg;
        pg.durationSec = 12.0;
        upic::Arc a; a.id = 1;
        a.points = { { 2.0, 200.0 }, { 6.0, 800.0 } };
        pg.arcs.push_back (a);
        ScoreEditor ed;
        ed.setModelLock (&lock);
        ed.bind (&pg, &waves, &ph, nullptr);
        ed.setSize (1000, 400);

        // Zoom In / Zoom Out
        ed.zoomIn();
        check (ed.getTimeZoom() > 1.0 && ed.getFreqZoom() > 1.0,
               "F6 Zoom In raises the zoom",
               juce::String (ed.getTimeZoom(), 3) + "/" + juce::String (ed.getFreqZoom(), 3));
        ed.zoomOut();
        check (std::abs (ed.getTimeZoom() - 1.0) < 1e-9
               && std::abs (ed.getFreqZoom() - 1.0) < 1e-9,
               "F6 Zoom Out undoes Zoom In");

        // Fit Page
        ed.zoomIn();
        ed.zoomIn();
        ed.fitPage();
        check (upic::exactlyEqual (ed.getTimeZoom(), 1.0) && upic::exactlyEqual (ed.getTimeOffset(), 0.0)
               && upic::exactlyEqual (ed.getFreqZoom(), 1.0) && upic::exactlyEqual (ed.getFreqOffset(), 0.0),
               "F6 Fit Page goes back to zoom 1 and offset 0",
               juce::String (ed.getTimeZoom(), 3) + "/" + juce::String (ed.getTimeOffset(), 3));

        // Reset Zoom: 1x, but the centre stays (unlike Fit Page)
        ed.zoomIn();
        const double centreBefore = ed.getTimeOffset() + 12.0 / (2.0 * ed.getTimeZoom());
        ed.resetZoom();
        const double centreAfter = ed.getTimeOffset() + 12.0 / (2.0 * ed.getTimeZoom());
        check (upic::exactlyEqual (ed.getTimeZoom(), 1.0) && upic::exactlyEqual (ed.getFreqZoom(), 1.0)
               && std::abs (centreAfter - centreBefore) < 1e-9,
               "F6 Reset Zoom goes back to 1x and keeps the centre",
               juce::String (centreBefore, 4) + " -> " + juce::String (centreAfter, 4));

        // Fit Selection brackets the selection's time and pitch
        ed.setSelectedArcs ({ 1 });
        ed.fitSelection();
        const double t0 = ed.getTimeOffset();
        const double t1 = t0 + 12.0 / ed.getTimeZoom();
        check (t0 <= 2.0 && t1 >= 6.0,
               "F6 Fit Selection brackets the selection's time",
               juce::String (t0, 3) + " .. " + juce::String (t1, 3));
        const double n0 = upic::freqToNormYIn (200.0, ed.ambitusLo(), ed.ambitusHi());
        const double n1 = upic::freqToNormYIn (800.0, ed.ambitusLo(), ed.ambitusHi());
        const double f0 = ed.getFreqOffset();
        const double f1 = f0 + 1.0 / ed.getFreqZoom();
        check (f0 <= n0 && f1 >= n1,
               "F6 Fit Selection brackets the selection's pitch",
               juce::String (f0, 3) + " .. " + juce::String (f1, 3));

        // the readout round-trips through the editor's own mapping
        {
            const auto px = 300.0f, py = 120.0f;
            const double tSec = ed.xToTime (px);
            const double hz = ed.yToFreq (py);
            const float xBack = ed.timeToX (tSec);
            const float yBack = ed.freqToY (hz);
            check (std::abs (xBack - px) <= 1.0f && std::abs (yBack - py) <= 1.0f,
                   "F6 the readout round-trips through the editor's mapping",
                   juce::String (xBack, 2) + "," + juce::String (yBack, 2)
                   + " vs " + juce::String (px, 2) + "," + juce::String (py, 2));
        }

        // --- the numeric edit ---
        ed.fitPage();
        double anchorT = 0.0, anchorF = 0.0;
        check (ed.selectionAnchor (anchorT, anchorF),
               "F6 the selection has an anchor");
        check (std::abs (anchorT - 2.0) < 1e-9 && std::abs (anchorF - 200.0) < 1e-9,
               "F6 the anchor is the selection's first point",
               juce::String (anchorT, 4) + " / " + juce::String (anchorF, 4));

        // the time edit shifts the selection, like a drag does
        check (ed.setSelectionTime (3.5),
               "F6 the numeric time edit is accepted");
        check (std::abs (pg.arcs[0].points[0].t - 3.5) < 1e-9
               && std::abs (pg.arcs[0].points[1].t - 7.5) < 1e-9,
               "F6 the numeric time edit shifts every point of the selection",
               juce::String (pg.arcs[0].points[0].t, 4) + " / "
               + juce::String (pg.arcs[0].points[1].t, 4));

        // the frequency edit scales it, like a drag does
        check (ed.setSelectionFreq (400.0),
               "F6 the numeric frequency edit is accepted");
        check (std::abs (pg.arcs[0].points[0].freq - 400.0) < 1e-6
               && std::abs (pg.arcs[0].points[1].freq - 1600.0) < 1e-6,
               "F6 the numeric frequency edit scales every point of the selection",
               juce::String (pg.arcs[0].points[0].freq, 3) + " / "
               + juce::String (pg.arcs[0].points[1].freq, 3));

        // the same edit through a drag: the model state is the same
        {
            // the drag moves the selection the way the numeric edit does:
            // the time shifts and the frequency scales by a ratio
            upic::Page pg2 = pg;
            const auto before = pg2.arcs[0].points;
            std::vector<upic::ArcPoint> expected;
            for (auto& p : before)
                expected.push_back ({ juce::jlimit (0.0, pg2.durationSec, p.t + 1.5),
                                      juce::jlimit (upic::kMinFreq, upic::kMaxFreq, p.freq * 2.0) });
            std::stable_sort (expected.begin(), expected.end(),
                              [] (const upic::ArcPoint& x, const upic::ArcPoint& y){ return x.t < y.t; });

            // the same shift and scale through the numeric edit
            ScoreEditor ed2;
            ed2.setModelLock (&lock);
            ed2.bind (&pg2, &waves, &ph, nullptr);
            ed2.setSize (1000, 400);
            ed2.setSelectedArcs ({ 1 });
            const double aT = pg2.arcs[0].points.front().t;
            const double aF = pg2.arcs[0].points.front().freq;
            ed2.setSelectionTime (aT + 1.5);
            ed2.setSelectionFreq (aF * 2.0);

            bool same = pg2.arcs[0].points.size() == expected.size();
            for (size_t i = 0; same && i < expected.size(); ++i)
                same = std::abs (pg2.arcs[0].points[i].t - expected[i].t) < 1e-9
                    && std::abs (pg2.arcs[0].points[i].freq - expected[i].freq) < 1e-6;
            check (same,
                   "F6 the numeric edit moves the selection the way a drag does",
                   pg2.arcs[0].points.size() == expected.size()
                       ? juce::String (pg2.arcs[0].points[0].t, 4) + "/"
                           + juce::String (pg2.arcs[0].points[0].freq, 3)
                       : juce::String ("point count "));
        }
    }

    // --- the simplification follows the view, and Fine mode keeps all ----
    {
        // a wavy stroke: the RDP simplification drops the small wiggles at
        // 1x and keeps them at 16x
        auto stroke = [] (ScoreEditor& ed, std::vector<juce::Point<float>>& pts)
        {
            const auto b = ed.getLocalBounds().toFloat();
            const float x0 = b.getX() + b.getWidth() * 0.15f;
            const float x1 = b.getX() + b.getWidth() * 0.85f;
            const float yc = b.getY() + b.getHeight() * 0.30f;
            const int n = 120;
            pts.clear();
            for (int i = 0; i <= n; ++i)
            {
                const float u = (float) i / (float) n;
                pts.push_back ({ x0 + (x1 - x0) * u,
                                 yc + std::sin (u * 18.0f) * 6.0f });
            }
        };

        auto drawStroke = [] (ScoreEditor& ed, const std::vector<juce::Point<float>>& pts)
        {
            const auto now = juce::Time::getCurrentTime();
            const auto src = juce::Desktop::getInstance().getMainMouseSource();
            juce::MouseEvent down (src, pts.front(), juce::ModifierKeys(), 1.0f,
                                   0.0f, 0.0f, 0.0f, 0.0f, &ed, &ed, now,
                                   pts.front(), now, 1, false);
            ed.mouseDown (down);
            for (size_t i = 1; i < pts.size(); ++i)
            {
                juce::MouseEvent drag (src, pts[i], juce::ModifierKeys(), 1.0f,
                                       0.0f, 0.0f, 0.0f, 0.0f, &ed, &ed, now,
                                       pts.front(), now, 1, true);
                ed.mouseDrag (drag);
            }
            juce::MouseEvent up (src, pts.back(), juce::ModifierKeys(), 1.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, &ed, &ed, now,
                                 pts.front(), now, 1, true);
            ed.mouseUp (up);
        };

        auto countPoints = [] (ScoreEditor& ed) -> int
        {
            return SelfTestAccess::lastArcPointCount (ed);
        };

        // 1x
        int at1x = 0, at16x = 0, fine = 0;
        {
            auto waves = upic::defaultWaveforms();
            double ph = 0.0;
            juce::CriticalSection lock;
            upic::Page pg;
            pg.durationSec = 30.0;
            ScoreEditor ed;
            ed.setModelLock (&lock);
            ed.bind (&pg, &waves, &ph, nullptr);
            ed.setSize (1000, 400);
            ed.setTool (ScoreEditor::Draw);
            std::vector<juce::Point<float>> pts;
            stroke (ed, pts);
            drawStroke (ed, pts);
            at1x = countPoints (ed);
        }
        // 16x
        {
            auto waves = upic::defaultWaveforms();
            double ph = 0.0;
            juce::CriticalSection lock;
            upic::Page pg;
            pg.durationSec = 30.0;
            ScoreEditor ed;
            ed.setModelLock (&lock);
            ed.bind (&pg, &waves, &ph, nullptr);
            ed.setSize (1000, 400);
            ed.setTool (ScoreEditor::Draw);
            for (int i = 0; i < 8; ++i) ed.zoomIn();   // 1.25^8 = 5.96
            ed.zoomIn(); ed.zoomIn(); ed.zoomIn();      // 11.6 -> clamped to 16
            std::vector<juce::Point<float>> pts;
            stroke (ed, pts);
            drawStroke (ed, pts);
            at16x = countPoints (ed);
        }
        // Fine mode
        {
            auto waves = upic::defaultWaveforms();
            double ph = 0.0;
            juce::CriticalSection lock;
            upic::Page pg;
            pg.durationSec = 30.0;
            ScoreEditor ed;
            ed.setModelLock (&lock);
            ed.bind (&pg, &waves, &ph, nullptr);
            ed.setSize (1000, 400);
            ed.setTool (ScoreEditor::Draw);
            ed.setFineDrawing (true);
            std::vector<juce::Point<float>> pts;
            stroke (ed, pts);
            drawStroke (ed, pts);
            fine = countPoints (ed);
        }

        check (at1x > 0, "F6 the 1x stroke makes an arc", juce::String (at1x));
        check (at16x > at1x,
               "F6 a zoomed-in stroke keeps more points than the same stroke at 1x",
               juce::String (at1x) + " -> " + juce::String (at16x));
        check (fine > at1x && fine >= at16x,
               "F6 Fine mode keeps every sampled point",
               juce::String (at1x) + " / " + juce::String (at16x) + " / " + juce::String (fine));
    }

    // --- the app's view bar is wired to the commands ----------------------
    {
        std::function<juce::Component*(juce::Component&, const juce::String&)> findByNameF6 =
            [&findByNameF6] (juce::Component& c, const juce::String& n) -> juce::Component* {
                if (c.getName() == n) return &c;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                    if (auto* r = findByNameF6 (*c.getChildComponent (i), n)) return r;
                return nullptr;
            };

        auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
        mc.setSize (1280, 800);
        auto find = [&] (const juce::String& n) { return findByNameF6 (mc, n); };
        auto* scoreEd = dynamic_cast<ScoreEditor*> (find ("score"));

        auto* zoomIn = dynamic_cast<juce::Button*> (find ("zoomInBtn"));
        auto* fit = dynamic_cast<juce::Button*> (find ("fitBtn"));
        auto* fine = dynamic_cast<juce::Button*> (find ("fineBtn"));
        auto* readout = find ("readoutLab");
        check (zoomIn != nullptr && fit != nullptr && fine != nullptr && readout != nullptr
               && scoreEd != nullptr,
               "F6 the view bar carries the commands and the readout");

        if (zoomIn != nullptr && fit != nullptr && fine != nullptr && scoreEd != nullptr)
        {
            scoreEd->zoomIn();
            const double z = scoreEd->getTimeZoom();
            zoomIn->onClick();
            check (scoreEd->getTimeZoom() > z,
                   "F6 the view bar's Zoom In reaches the editor",
                   juce::String (z, 3) + " -> " + juce::String (scoreEd->getTimeZoom(), 3));

            fit->onClick();
            check (upic::exactlyEqual (scoreEd->getTimeZoom(), 1.0) && upic::exactlyEqual (scoreEd->getTimeOffset(), 0.0),
                   "F6 the view bar's Fit reaches the editor");

            fine->onClick();
            check (scoreEd->getFineDrawing(),
                   "F6 the view bar's Fine toggle reaches the editor");
            fine->onClick();
            check (! scoreEd->getFineDrawing(),
                   "F6 the view bar's Fine toggle switches back");
        }
    }
}

//==============================================================================
// The collapse controls: four buttons in the permanent strip. Panels closes
// every open tool surface; Collapse puts the tool area away and brings it
// back; Layers hides the canvas guide layers; Close all does the three at
// once. They are view state only - no piece change, no undo step, and the
// sieve and zone model state are untouched.
void upic::runCollapseChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    std::function<juce::Component*(juce::Component&, const juce::String&)> findByName =
        [&findByName] (juce::Component& c, const juce::String& n) -> juce::Component* {
            if (c.getName() == n) return &c;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                if (auto* r = findByName (*c.getChildComponent (i), n)) return r;
            return nullptr;
        };
    std::function<juce::Button*(juce::Component&, const juce::String&)> findButton =
        [&findButton] (juce::Component& c, const juce::String& text) -> juce::Button* {
            if (auto* b = dynamic_cast<juce::Button*> (&c))
                if (b->getButtonText() == text) return b;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
                if (auto* r = findButton (*c.getChildComponent (i), text)) return r;
            return nullptr;
        };

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);

    auto find = [&] (const juce::String& n) { return findByName (mc, n); };
    auto* score = dynamic_cast<ScoreEditor*> (find ("score"));
    auto* panelsBtn = dynamic_cast<juce::TextButton*> (find ("closePanelsBtn"));
    auto* collapseBtn = dynamic_cast<juce::TextButton*> (find ("collapseToolsBtn"));
    auto* layersBtn = dynamic_cast<juce::TextButton*> (find ("hideLayersBtn"));
    auto* allBtn = dynamic_cast<juce::TextButton*> (find ("closeAllToolsBtn"));
    auto* waveTog = findButton (mc, "Wave");
    auto* envTog = findButton (mc, "Env");

    check (score != nullptr && panelsBtn != nullptr && collapseBtn != nullptr
           && layersBtn != nullptr && allBtn != nullptr
           && waveTog != nullptr && envTog != nullptr,
           "collapse: the four controls and the view toggles exist");
    if (score == nullptr || panelsBtn == nullptr || collapseBtn == nullptr
        || layersBtn == nullptr || allBtn == nullptr
        || waveTog == nullptr || envTog == nullptr)
        return;

    // --- the four controls live in the permanent strip --------------------
    {
        const auto strip = SelfTestAccess::permanentStripBounds (mc);
        check (strip.contains (panelsBtn->getBounds())
               && strip.contains (collapseBtn->getBounds())
               && strip.contains (layersBtn->getBounds())
               && strip.contains (allBtn->getBounds()),
               "collapse: the four controls live in the permanent strip",
               strip.toString());
        check (upic::buttonIcons::iconName (*panelsBtn) == "x"
               && upic::buttonIcons::iconName (*collapseBtn) == "panel-bottom"
               && upic::buttonIcons::iconName (*layersBtn) == "layers"
               && upic::buttonIcons::iconName (*allBtn) == "x",
               "collapse: the four controls carry their icons");
        check (upic::buttonIcons::declaredRole (*collapseBtn)
                   == upic::ui_metrics::control_roles::tab
               && upic::buttonIcons::declaredRole (*layersBtn)
                   == upic::ui_metrics::control_roles::tab,
               "collapse: the two toggles wear the tab role");
        check (! panelsBtn->getToggleState() && ! collapseBtn->getToggleState()
               && ! layersBtn->getToggleState(),
               "collapse: the three stateful faces start off");
    }

    // --- the four controls own the real click -----------------------------
    // An open tool surface is a full-window child, so a click at the Panels
    // button has to land on the button and not on the panel's backdrop.
    {
        // A component created in a test starts hidden; getComponentAt (like
        // the window's mouse dispatch) only walks a visible root.
        mc.setVisible (true);
        auto hitAtCentre = [&mc] (const juce::Component& c) -> juce::Component*
        {
            return mc.getComponentAt (c.getBounds().getCentre());
        };
        auto clickCentre = [&mc] (const juce::Component& c) -> juce::Component*
        {
            const auto centre = c.getBounds().getCentre();
            auto* hit = mc.getComponentAt (centre);
            if (hit == nullptr) return nullptr;

            const auto now = juce::Time::getCurrentTime();
            const auto src = juce::Desktop::getInstance().getMainMouseSource();
            const auto local = hit->getLocalPoint (&mc, centre.toFloat());
            juce::MouseEvent down (src, local, juce::ModifierKeys(), 1.0f,
                                   0.0f, 0.0f, 0.0f, 0.0f, hit, hit, now,
                                   local, now, 1, false);
            hit->mouseDown (down);
            juce::MouseEvent up (src, local, juce::ModifierKeys(), 1.0f,
                                 0.0f, 0.0f, 0.0f, 0.0f, hit, hit, now,
                                 local, now, 1, false);
            hit->mouseUp (up);
            return hit;
        };

        check (hitAtCentre (*panelsBtn) == panelsBtn
               && hitAtCentre (*collapseBtn) == collapseBtn
               && hitAtCentre (*layersBtn) == layersBtn
               && hitAtCentre (*allBtn) == allBtn,
               "collapse: the four controls own their centres in the normal view");

        SelfTestAccess::setShowHints (mc, true);
        SelfTestAccess::openFreqTable (mc, 0);
        SelfTestAccess::openSeqPanel (mc);
        SelfTestAccess::openPerfView (mc);
        SelfTestAccess::openChannelPanel (mc);
        SelfTestAccess::openSampleExtract (mc);
        // The two settings surfaces are exclusive: showing the audio overlay
        // closes the MIDI/OSC one, so it is the open overlay here.
        SelfTestAccess::showAudioOverlay (mc);

        check (hitAtCentre (*panelsBtn) == panelsBtn
               && hitAtCentre (*collapseBtn) == collapseBtn
               && hitAtCentre (*layersBtn) == layersBtn
               && hitAtCentre (*allBtn) == allBtn,
               "collapse: the four controls sit above every open tool surface");

        // M38: the amplitude-table and arc-group overlays are modal: their
        // full-window shell owns the click and the disabled background
        // controls stay beneath it (no hover highlight, no click-through).
        SelfTestAccess::openAmpTableEditor (mc);
        check (hitAtCentre (*panelsBtn) != panelsBtn
               && hitAtCentre (*collapseBtn) != collapseBtn,
               "collapse: the amplitude-table overlay owns the background buttons");
        SelfTestAccess::closeAmpTableEditor (mc);
        SelfTestAccess::openGroupPanel (mc);
        check (hitAtCentre (*panelsBtn) != panelsBtn
               && hitAtCentre (*collapseBtn) != collapseBtn,
               "collapse: the arc-group overlay owns the background buttons");
        SelfTestAccess::closeGroupPanel (mc);
        SelfTestAccess::setShowHints (mc, true);
        SelfTestAccess::openFreqTable (mc, 0);
        SelfTestAccess::openSeqPanel (mc);
        SelfTestAccess::openPerfView (mc);
        SelfTestAccess::openChannelPanel (mc);
        SelfTestAccess::openSampleExtract (mc);
        SelfTestAccess::showAudioOverlay (mc);

        // A narrow window wraps the strip onto more rows; the controls still
        // own their centres above the full-window surfaces.
        mc.setSize (900, 600);
        check (hitAtCentre (*panelsBtn) == panelsBtn
               && hitAtCentre (*collapseBtn) == collapseBtn
               && hitAtCentre (*layersBtn) == layersBtn
               && hitAtCentre (*allBtn) == allBtn,
               "collapse: the four controls stay clickable in a wrapped strip");
        mc.setSize (1280, 800);

        auto* audioOverlay = SelfTestAccess::overlay (mc, "audio");
        auto* settingsOverlay = SelfTestAccess::overlay (mc, "settings");
        auto* hit = clickCentre (*panelsBtn);
        check (hit == panelsBtn,
               "collapse: a real click at Panels lands on the Panels button",
               hit != nullptr ? hit->getName() : juce::String ("none"));
        check (! SelfTestAccess::freqTableOpen (mc)
               && ! SelfTestAccess::seqPanelOpen (mc)
               && ! SelfTestAccess::perfViewOpen (mc)
               && ! SelfTestAccess::channelPanelOpen (mc)
               && ! SelfTestAccess::sampleExtractPanelOpen (mc)
               && ! SelfTestAccess::showHintsState (mc)
               && audioOverlay != nullptr && ! audioOverlay->isVisible(),
               "collapse: a real click on Panels closes every open tool surface");

        // The MIDI/OSC settings overlay is the other exclusive surface.
        SelfTestAccess::showSettingsOverlay (mc);
        const bool settingsShown = settingsOverlay != nullptr && settingsOverlay->isVisible();
        auto* hit2 = clickCentre (*panelsBtn);
        check (settingsShown && hit2 == panelsBtn
               && settingsOverlay != nullptr && ! settingsOverlay->isVisible(),
               "collapse: a real click on Panels closes the settings overlay");

        // Collapse is a real toggle click too: the first real click folds
        // every toolbar card to its header, the second brings them back.
        auto* fileControls = find ("drawToolBtn0");
        auto* collapseHit = clickCentre (*collapseBtn);
        check (collapseHit == collapseBtn
               && SelfTestAccess::toolsCollapsed (mc)
               && fileControls != nullptr && ! fileControls->isVisible(),
               "collapse: a real click at Collapse folds the toolbar cards");
        collapseHit = clickCentre (*collapseBtn);
        check (collapseHit == collapseBtn
               && ! SelfTestAccess::toolsCollapsed (mc)
               && fileControls != nullptr && fileControls->isVisible(),
               "collapse: a second real click at Collapse brings the toolbar cards back");
    }

    const juce::String piece0 = juce::JSON::toString (mc.pieceToVar());
    const int undo0 = mc.undoDepth();
    const bool sieve0 = score->getSieveOn();
    const int sieveM0 = score->getSieveM();
    const std::vector<int> sieveR0 = score->getSieveR();

    // --- Panels: every open tool surface and the editor panels go ---------
    {
        // The real Panels click above turned the editor panels off; bring
        // them back so Panels can be seen closing them here.
        waveTog->setToggleState (true, juce::dontSendNotification);
        waveTog->onClick();
        envTog->setToggleState (true, juce::dontSendNotification);
        envTog->onClick();
        SelfTestAccess::setShowHints (mc, true);
        SelfTestAccess::openFreqTable (mc, 0);
        SelfTestAccess::openAmpTableEditor (mc);
        SelfTestAccess::openGroupPanel (mc);
        SelfTestAccess::openSeqPanel (mc);
        SelfTestAccess::openPerfView (mc);
        SelfTestAccess::openChannelPanel (mc);
        SelfTestAccess::openSampleExtract (mc);
        SelfTestAccess::showSettingsOverlay (mc);
        SelfTestAccess::showClearOverlay (mc);

        auto* settings = SelfTestAccess::overlay (mc, "settings");
        auto* clear = SelfTestAccess::overlay (mc, "clear");
        const bool open = SelfTestAccess::freqTableOpen (mc)
            && SelfTestAccess::ampTableEditorOpen (mc)
            && SelfTestAccess::groupPanelOpen (mc)
            && SelfTestAccess::seqPanelOpen (mc)
            && SelfTestAccess::perfViewOpen (mc)
            && SelfTestAccess::channelPanelOpen (mc)
            && SelfTestAccess::sampleExtractPanelOpen (mc)
            && settings != nullptr && settings->isVisible()
            && clear != nullptr && clear->isVisible()
            && SelfTestAccess::waveEditorVisible (mc)
            && SelfTestAccess::envelopeEditorVisible (mc)
            && waveTog->getToggleState() && envTog->getToggleState();
        check (open, "collapse: the tool surfaces and editor panels are open for Panels");

        const juce::String pieceBefore = juce::JSON::toString (mc.pieceToVar());
        const int undoBefore = mc.undoDepth();
        panelsBtn->onClick();

        check (! SelfTestAccess::freqTableOpen (mc)
               && ! SelfTestAccess::ampTableEditorOpen (mc)
               && ! SelfTestAccess::groupPanelOpen (mc)
               && ! SelfTestAccess::seqPanelOpen (mc)
               && ! SelfTestAccess::perfViewOpen (mc)
               && ! SelfTestAccess::channelPanelOpen (mc)
               && ! SelfTestAccess::sampleExtractPanelOpen (mc)
               && settings != nullptr && ! settings->isVisible(),
               "collapse: Panels closes every open tool surface");
        check (clear != nullptr && clear->isVisible(),
               "collapse: Panels leaves the clear-page confirmation alone");
        check (! SelfTestAccess::showHintsState (mc)
               && ! SelfTestAccess::hintsToggleOn (mc)
               && ! SelfTestAccess::hintsSidebarVisible (mc),
               "collapse: Panels closes the hints and turns Hints off");
        check (! SelfTestAccess::waveEditorShown (mc)
               && ! SelfTestAccess::envelopeEditorShown (mc)
               && ! waveTog->getToggleState() && ! envTog->getToggleState()
               && ! SelfTestAccess::waveEditorVisible (mc)
               && ! SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: Panels hides the envelope and waveform panels and turns Wave/Env off");
        check (panelsBtn->getToggleState(),
               "collapse: the Panels face lights up once the panels are closed");
        {
            auto* fileFoldAfterPanels = dynamic_cast<juce::Button*> (find ("drawingFoldBtn"));
            auto* settingsAfterPanels = find ("drawToolBtn0");
            check (fileFoldAfterPanels != nullptr && fileFoldAfterPanels->getToggleState()
                   && settingsAfterPanels != nullptr && settingsAfterPanels->isVisible(),
                   "collapse: Panels leaves the toolbar cards to Collapse");
        }
        check (juce::JSON::toString (mc.pieceToVar()) == pieceBefore
               && mc.undoDepth() == undoBefore,
               "collapse: Panels changes no piece state and adds no undo step");
        SelfTestAccess::closeOverlays (mc);
    }

    // the audio overlay goes through its own close path
    {
        SelfTestAccess::showAudioOverlay (mc);
        auto* audio = SelfTestAccess::overlay (mc, "audio");
        check (audio != nullptr && audio->isVisible(),
               "collapse: the audio settings overlay is open for Panels");
        panelsBtn->onClick();
        check (audio != nullptr && ! audio->isVisible(),
               "collapse: Panels closes the audio settings overlay");
    }

    // the hints drawer in a focus view closes with Panels too
    {
        SelfTestAccess::setShowHints (mc, true);
        mc.setFocusedPanel (MainComponent::FocusPanel::score);
        check (SelfTestAccess::hintsDrawerVisible (mc),
               "collapse: the score focus gives the hints their drawer");
        panelsBtn->onClick();
        check (! SelfTestAccess::hintsDrawerVisible (mc)
               && ! SelfTestAccess::showHintsState (mc),
               "collapse: Panels closes the hints drawer");
        mc.setFocusedPanel (MainComponent::FocusPanel::none);
        SelfTestAccess::setShowHints (mc, true);
    }

    // Panels turned the editor panels off; Restore brings them back.
    {
        check (! SelfTestAccess::waveEditorVisible (mc)
               && ! SelfTestAccess::envelopeEditorVisible (mc)
               && ! waveTog->getToggleState() && ! envTog->getToggleState(),
               "collapse: the editor panels are still closed before Restore");
        auto* restoreAfterPanels = dynamic_cast<juce::Button*> (find ("restoreGroupsBtn"));
        check (restoreAfterPanels != nullptr,
               "collapse: the Restore button is there for the editor panels");
        if (restoreAfterPanels != nullptr)
            restoreAfterPanels->onClick();
        check (SelfTestAccess::waveEditorShown (mc)
               && SelfTestAccess::envelopeEditorShown (mc)
               && waveTog->getToggleState() && envTog->getToggleState()
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc)
               && ! panelsBtn->getToggleState(),
               "collapse: Restore brings the envelope and waveform panels back");
    }

    // Panels is a toggle in behaviour: a second press from the closed state
    // brings the panels back, and a further press closes them again.
    panelsBtn->onClick();
    check (! SelfTestAccess::waveEditorVisible (mc)
           && ! SelfTestAccess::envelopeEditorVisible (mc)
           && panelsBtn->getToggleState(),
           "collapse: Panels closes the editor panels again and lights its face");
    panelsBtn->onClick();
    check (SelfTestAccess::waveEditorVisible (mc)
           && SelfTestAccess::envelopeEditorVisible (mc)
           && waveTog->getToggleState() && envTog->getToggleState()
           && ! panelsBtn->getToggleState(),
           "collapse: a second Panels press brings the envelope and waveform panels back");
    panelsBtn->onClick();
    check (! SelfTestAccess::waveEditorVisible (mc)
           && ! SelfTestAccess::envelopeEditorVisible (mc)
           && panelsBtn->getToggleState(),
           "collapse: Panels closes the editor panels for the toggle checks");

    // Panels again, then the Wave and Env toggles bring the panels back one
    // by one for the Collapse and Layers checks.
    SelfTestAccess::setShowHints (mc, true);
    waveTog->setToggleState (true, juce::dontSendNotification);
    waveTog->onClick();
    envTog->setToggleState (true, juce::dontSendNotification);
    envTog->onClick();
    check (SelfTestAccess::waveEditorVisible (mc)
           && SelfTestAccess::envelopeEditorVisible (mc),
           "collapse: the Wave and Env toggles bring the editor panels back");

    // --- Layers: the canvas's guide layers go; the arcs stay --------------
    {
        auto* geoQuick = dynamic_cast<juce::ToggleButton*> (find ("snapToGeoBtn"));
        SelfTestAccess::setSnapToGeometryUi (mc, true);
        check (! SelfTestAccess::canvasLayersHidden (mc)
               && score->getShowGrid() && score->getShowGuides() && score->getShowHints()
               && score->getSnapToGeometry() && geoQuick != nullptr
               && geoQuick->getToggleState(),
               "collapse: the canvas guide layers start visible");

        layersBtn->setToggleState (true, juce::dontSendNotification);
        layersBtn->onClick();
        check (SelfTestAccess::canvasLayersHidden (mc) && layersBtn->getToggleState()
               && ! score->getShowGrid() && ! score->getShowGuides()
               && ! score->getShowHints() && score->getSnapToGeometry()
               && geoQuick != nullptr && geoQuick->getToggleState(),
               "collapse: Layers hides the grid, the guides and the canvas hints");
        check (SelfTestAccess::showHintsState (mc)
               && SelfTestAccess::hintsToggleOn (mc)
               && SelfTestAccess::hintsSidebarVisible (mc),
               "collapse: Layers leaves the Hints sidebar to its own toggle");

        layersBtn->setToggleState (false, juce::dontSendNotification);
        layersBtn->onClick();
        check (! SelfTestAccess::canvasLayersHidden (mc)
               && score->getShowGrid() && score->getShowGuides() && score->getShowHints()
               && score->getSnapToGeometry(),
               "collapse: Layers brings the canvas guide layers back");
        check (juce::JSON::toString (mc.pieceToVar()) == piece0
               && mc.undoDepth() == undo0
               && score->getSieveOn() == sieve0 && score->getSieveM() == sieveM0
               && score->getSieveR() == sieveR0,
               "collapse: Layers changes no piece state, undo step or sieve");

        // the on-canvas hints follow both switches
        SelfTestAccess::setShowHints (mc, false);
        layersBtn->setToggleState (true, juce::dontSendNotification);
        layersBtn->onClick();
        check (! score->getShowHints() && score->getSnapToGeometry(),
               "collapse: hiding the layers hides the canvas hints");
        layersBtn->setToggleState (false, juce::dontSendNotification);
        layersBtn->onClick();
        check (score->getShowGrid() && score->getShowGuides()
               && ! score->getShowHints() && score->getSnapToGeometry(),
               "collapse: showing the layers keeps Hints off when its toggle is off");

        // Restore is the way back from Layers too.
        layersBtn->setToggleState (true, juce::dontSendNotification);
        layersBtn->onClick();
        check (SelfTestAccess::canvasLayersHidden (mc)
               && layersBtn->getToggleState()
               && ! score->getShowGrid() && ! score->getShowGuides()
               && score->getSnapToGeometry(),
               "collapse: the layers are hidden before Restore");
        {
            auto* restoreAfterLayers = dynamic_cast<juce::Button*> (find ("restoreGroupsBtn"));
            check (restoreAfterLayers != nullptr,
                   "collapse: the Restore button is there for the layers");
            if (restoreAfterLayers != nullptr)
                restoreAfterLayers->onClick();
        }
        check (! SelfTestAccess::canvasLayersHidden (mc)
               && ! layersBtn->getToggleState()
               && score->getShowGrid() && score->getShowGuides()
               && score->getSnapToGeometry(),
               "collapse: Restore brings the canvas guide layers back");
        SelfTestAccess::setShowHints (mc, true);
        SelfTestAccess::setSnapToGeometryUi (mc, false);
    }

    // --- Collapse: the toolbar cards fold and come back -------------------
    {
        check (SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc)
               && waveTog->getToggleState() && envTog->getToggleState(),
               "collapse: the editors start visible");

        // Collapse folds every toolbar card (File, Transport, Sequences, ...)
        // to its header; the user's own fold levels must come back on the
        // second press. The editors, open panels and layers are separate.
        auto* fileFold = dynamic_cast<juce::Button*> (find ("drawingFoldBtn"));
        auto* transportFold = dynamic_cast<juce::Button*> (find ("transportFoldBtn"));
        auto* seqFold = dynamic_cast<juce::Button*> (find ("seqFoldBtn"));
        auto* levelsFold = dynamic_cast<juce::Button*> (find ("levelsFoldBtn"));
        auto* restoreBtn = dynamic_cast<juce::Button*> (find ("restoreGroupsBtn"));
        auto* settingsC = find ("drawToolBtn0");
        auto* seqBtnC = find ("seqBtn");
        auto* seqRecC = find ("seqRecBtn");
        auto* intenC = find ("intenSlider");
        check (fileFold != nullptr && transportFold != nullptr && seqFold != nullptr
               && levelsFold != nullptr && restoreBtn != nullptr
               && settingsC != nullptr && seqBtnC != nullptr
               && seqRecC != nullptr && intenC != nullptr
               && fileFold->getToggleState() && transportFold->getToggleState()
               && seqFold->getToggleState() && levelsFold->getToggleState()
               && settingsC->isVisible() && seqBtnC->isVisible()
               && seqRecC->isVisible() && intenC->isVisible(),
               "collapse: the toolbar cards start expanded for Collapse");
        if (fileFold == nullptr || transportFold == nullptr || seqFold == nullptr
            || levelsFold == nullptr || restoreBtn == nullptr
            || settingsC == nullptr || seqBtnC == nullptr
            || seqRecC == nullptr || intenC == nullptr)
            return;

        // Fold the Levels card one by one first: that level is the user's
        // own state and Collapse must leave it alone.
        levelsFold->onClick();
        check (mc.groupLevelFor ("levels") == MainComponent::GroupLevel::collapsed
               && ! intenC->isVisible(),
               "collapse: a card folded one by one hides its controls");

        SelfTestAccess::openGroupPanel (mc);
        SelfTestAccess::openSeqPanel (mc);
        SelfTestAccess::openPerfView (mc);
        SelfTestAccess::openChannelPanel (mc);
        SelfTestAccess::openFreqTable (mc, 0);

        collapseBtn->setToggleState (true, juce::dontSendNotification);
        collapseBtn->onClick();
        check (SelfTestAccess::toolsCollapsed (mc) && collapseBtn->getToggleState()
               && waveTog->getToggleState() && envTog->getToggleState()
               && SelfTestAccess::waveEditorShown (mc)
               && SelfTestAccess::envelopeEditorShown (mc)
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: Collapse leaves the editors and their toggles alone");
        check (SelfTestAccess::groupPanelOpen (mc)
               && SelfTestAccess::seqPanelOpen (mc)
               && SelfTestAccess::perfViewOpen (mc)
               && SelfTestAccess::channelPanelOpen (mc)
               && SelfTestAccess::freqTableOpen (mc),
               "collapse: Collapse leaves the open tool panels and table cards alone");
        check (! fileFold->getToggleState() && ! transportFold->getToggleState()
               && ! seqFold->getToggleState() && ! levelsFold->getToggleState()
               && fileFold->isVisible() && transportFold->isVisible()
               && seqFold->isVisible() && levelsFold->isVisible()
               && ! settingsC->isVisible() && ! seqBtnC->isVisible()
               && ! seqRecC->isVisible() && ! intenC->isVisible(),
               "collapse: Collapse folds every toolbar card to its header");
        check (mc.groupLevelFor ("drawing") == MainComponent::GroupLevel::expanded
               && mc.groupLevelFor ("transport") == MainComponent::GroupLevel::expanded
               && mc.groupLevelFor ("seq") == MainComponent::GroupLevel::expanded
               && mc.groupLevelFor ("levels") == MainComponent::GroupLevel::collapsed,
               "collapse: Collapse keeps the user's own fold levels");
        check (juce::JSON::toString (mc.pieceToVar()) == piece0
               && mc.undoDepth() == undo0,
               "collapse: Collapse changes no piece state and adds no undo step");

        collapseBtn->setToggleState (false, juce::dontSendNotification);
        collapseBtn->onClick();
        check (! SelfTestAccess::toolsCollapsed (mc)
               && waveTog->getToggleState() && envTog->getToggleState()
               && SelfTestAccess::waveEditorShown (mc)
               && SelfTestAccess::envelopeEditorShown (mc)
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: a second press keeps the editors exactly as they were");
        check (fileFold->getToggleState() && transportFold->getToggleState()
               && seqFold->getToggleState() && ! levelsFold->getToggleState()
               && settingsC->isVisible() && seqBtnC->isVisible()
               && seqRecC->isVisible() && ! intenC->isVisible()
               && mc.groupLevelFor ("drawing") == MainComponent::GroupLevel::expanded
               && mc.groupLevelFor ("levels") == MainComponent::GroupLevel::collapsed,
               "collapse: a second press restores the toolbar cards exactly");
        check (SelfTestAccess::groupPanelOpen (mc)
               && SelfTestAccess::seqPanelOpen (mc)
               && SelfTestAccess::perfViewOpen (mc)
               && SelfTestAccess::channelPanelOpen (mc),
               "collapse: the open tool panels stay open across Collapse");

        // A click on a folded card's header while Collapse is on opens only
        // that card: the other cards stay folded, the collapse toggle stays
        // on and the user's own fold levels are untouched.
        collapseBtn->setToggleState (true, juce::dontSendNotification);
        collapseBtn->onClick();
        check (SelfTestAccess::toolsCollapsed (mc)
               && ! settingsC->isVisible() && fileFold->isVisible(),
               "collapse: the cards are folded before the header click");
        fileFold->onClick();
        check (SelfTestAccess::toolsCollapsed (mc)
               && collapseBtn->getToggleState()
               && fileFold->getToggleState()
               && settingsC->isVisible()
               && ! transportFold->getToggleState()
               && ! seqFold->getToggleState()
               && ! seqBtnC->isVisible() && ! seqRecC->isVisible()
               && mc.groupLevelFor ("drawing") == MainComponent::GroupLevel::expanded
               && mc.groupLevelFor ("levels") == MainComponent::GroupLevel::collapsed
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: a folded card's header opens only that card");

        // A second click folds that card back; another card then opens on
        // its own without opening the rest.
        fileFold->onClick();
        check (SelfTestAccess::toolsCollapsed (mc)
               && ! fileFold->getToggleState()
               && ! settingsC->isVisible(),
               "collapse: a second header click folds the card back");
        transportFold->onClick();
        check (SelfTestAccess::toolsCollapsed (mc)
               && transportFold->getToggleState()
               && ! fileFold->getToggleState()
               && ! seqFold->getToggleState()
               && ! settingsC->isVisible() && ! intenC->isVisible(),
               "collapse: another card's header opens only that card");

        // Switching Collapse off brings the user's own levels back: the
        // individually opened card is folded again and every card returns
        // to its own fold level.
        collapseBtn->setToggleState (false, juce::dontSendNotification);
        collapseBtn->onClick();
        check (! SelfTestAccess::toolsCollapsed (mc)
               && ! collapseBtn->getToggleState()
               && fileFold->getToggleState()
               && transportFold->getToggleState()
               && seqFold->getToggleState()
               && ! levelsFold->getToggleState()
               && settingsC->isVisible() && seqBtnC->isVisible()
               && seqRecC->isVisible() && ! intenC->isVisible()
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: switching Collapse off restores the user's own card levels");

        // Restore is the way back from Collapse as well.
        collapseBtn->setToggleState (true, juce::dontSendNotification);
        collapseBtn->onClick();
        check (SelfTestAccess::toolsCollapsed (mc) && ! settingsC->isVisible(),
               "collapse: the cards are folded before Restore");
        restoreBtn->onClick();
        check (! SelfTestAccess::toolsCollapsed (mc)
               && ! collapseBtn->getToggleState()
               && fileFold->getToggleState() && levelsFold->getToggleState()
               && settingsC->isVisible() && seqBtnC->isVisible()
               && seqRecC->isVisible() && intenC->isVisible()
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: Restore expands every toolbar card again");

        // A selective editor state is the editor toggles' own business:
        // Collapse and the editor toggles are separate.
        envTog->setToggleState (false, juce::dontSendNotification);
        envTog->onClick();
        check (SelfTestAccess::waveEditorShown (mc)
               && ! SelfTestAccess::envelopeEditorShown (mc),
               "collapse: Env off hides only the envelope editor");
        collapseBtn->setToggleState (true, juce::dontSendNotification);
        collapseBtn->onClick();
        check (SelfTestAccess::toolsCollapsed (mc) && waveTog->getToggleState()
               && ! envTog->getToggleState(),
               "collapse: Collapse is on before the editor toggle click");
        waveTog->setToggleState (false, juce::dontSendNotification);
        waveTog->onClick();
        check (SelfTestAccess::toolsCollapsed (mc)
               && ! SelfTestAccess::waveEditorVisible (mc)
               && ! SelfTestAccess::envelopeEditorVisible (mc)
               && ! settingsC->isVisible(),
               "collapse: an editor toggle leaves the collapsed toolbar cards alone");
        waveTog->setToggleState (true, juce::dontSendNotification);
        waveTog->onClick();
        envTog->setToggleState (true, juce::dontSendNotification);
        envTog->onClick();
        collapseBtn->setToggleState (false, juce::dontSendNotification);
        collapseBtn->onClick();
        check (! SelfTestAccess::toolsCollapsed (mc)
               && waveTog->getToggleState() && envTog->getToggleState()
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: the editor toggles and a second press leave every editor and card as they were");

        SelfTestAccess::closeGroupPanel (mc);
        SelfTestAccess::closeSeqPanel (mc);
        SelfTestAccess::closePerfView (mc);
        SelfTestAccess::closeChannelPanel (mc);
        mc.restoreAllGroups();
    }

    // --- Close all: the three at once -------------------------------------
    {
        SelfTestAccess::setShowHints (mc, true);
        SelfTestAccess::openGroupPanel (mc);
        SelfTestAccess::openChannelPanel (mc);
        check (SelfTestAccess::freqTableOpen (mc)
               && SelfTestAccess::groupPanelOpen (mc)
               && SelfTestAccess::channelPanelOpen (mc)
               && score->getShowGrid(),
               "collapse: the surfaces are open for Close all");

        // Collapse, then open one card from its header before Close all:
        // Close all must leave no card open behind the collapsed state.
        if (auto* fileFoldAll = dynamic_cast<juce::Button*> (find ("drawingFoldBtn")))
        {
            collapseBtn->setToggleState (true, juce::dontSendNotification);
            collapseBtn->onClick();
            fileFoldAll->onClick();
            check (SelfTestAccess::toolsCollapsed (mc)
                   && fileFoldAll->getToggleState()
                   && find ("drawToolBtn0") != nullptr
                   && find ("drawToolBtn0")->isVisible(),
                   "collapse: one card is open from its header before Close all");
        }

        const juce::String pieceBefore = juce::JSON::toString (mc.pieceToVar());
        const int undoBefore = mc.undoDepth();
        allBtn->onClick();

        check (! SelfTestAccess::freqTableOpen (mc)
               && ! SelfTestAccess::groupPanelOpen (mc)
               && ! SelfTestAccess::channelPanelOpen (mc)
               && ! SelfTestAccess::showHintsState (mc)
               && ! SelfTestAccess::hintsToggleOn (mc)
               && SelfTestAccess::toolsCollapsed (mc)
               && ! waveTog->getToggleState() && ! envTog->getToggleState()
               && ! SelfTestAccess::waveEditorVisible (mc)
               && ! SelfTestAccess::envelopeEditorVisible (mc)
               && SelfTestAccess::canvasLayersHidden (mc)
               && ! score->getShowGrid() && ! score->getShowGuides()
               && ! score->getShowHints()
               && panelsBtn->getToggleState()
               && collapseBtn->getToggleState() && layersBtn->getToggleState(),
               "collapse: Close all closes the panels, collapses the tools and hides the layers at once");
        {
            auto* fileFoldAfterAll = dynamic_cast<juce::Button*> (find ("drawingFoldBtn"));
            auto* settingsAfterAll = find ("drawToolBtn0");
            auto* seqBtnAfterAll = find ("seqBtn");
            check (fileFoldAfterAll != nullptr && ! fileFoldAfterAll->getToggleState()
                   && settingsAfterAll != nullptr && ! settingsAfterAll->isVisible()
                   && seqBtnAfterAll != nullptr && ! seqBtnAfterAll->isVisible(),
                   "collapse: Close all folds the toolbar cards too");
        }
        check (juce::JSON::toString (mc.pieceToVar()) == pieceBefore
               && mc.undoDepth() == undoBefore
               && score->getSieveOn() == sieve0
               && score->getSieveM() == sieveM0
               && score->getSieveR() == sieveR0,
               "collapse: Close all changes no piece state, undo step or sieve");
    }

    // --- the session settings round trip ----------------------------------
    {
        SelfTestAccess::setSnapToGeometryUi (mc, true);
        const auto saved = mc.sessionSettingsToVar();
        check (saved.hasProperty ("toolsCollapsed")
               && saved.hasProperty ("canvasLayersHidden")
               && saved.hasProperty ("showWaveEd")
               && saved.hasProperty ("showEnvEd")
               && saved.hasProperty ("snapToGeometry")
               && (bool) saved.getProperty ("snapToGeometry", false),
               "collapse: the session settings carry the collapse controls");

        collapseBtn->setToggleState (false, juce::dontSendNotification);
        collapseBtn->onClick();
        layersBtn->setToggleState (false, juce::dontSendNotification);
        layersBtn->onClick();
        check (! SelfTestAccess::toolsCollapsed (mc)
               && ! SelfTestAccess::canvasLayersHidden (mc)
               && ! SelfTestAccess::waveEditorVisible (mc)
               && ! SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: Collapse and Layers leave the closed editor panels closed");
        waveTog->setToggleState (true, juce::dontSendNotification);
        waveTog->onClick();
        envTog->setToggleState (true, juce::dontSendNotification);
        envTog->onClick();
        SelfTestAccess::setShowHints (mc, true);
        check (! SelfTestAccess::toolsCollapsed (mc)
               && ! SelfTestAccess::canvasLayersHidden (mc)
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc)
               && score->getShowGrid() && score->getShowGuides()
               && score->getShowHints() && score->getSnapToGeometry(),
               "collapse: the controls return the shell to its normal view");

        mc.sessionSettingsFromVar (saved);
        auto* geoRound = dynamic_cast<juce::ToggleButton*> (find ("snapToGeoBtn"));
        auto* geoRoundTip = dynamic_cast<ToolOptionsPopup*> (find ("toolOptionsPopup"));
        check (SelfTestAccess::toolsCollapsed (mc)
               && SelfTestAccess::canvasLayersHidden (mc)
               && panelsBtn->getToggleState()
               && collapseBtn->getToggleState() && layersBtn->getToggleState()
               && ! waveTog->getToggleState() && ! envTog->getToggleState()
               && ! SelfTestAccess::waveEditorVisible (mc)
               && ! SelfTestAccess::envelopeEditorVisible (mc)
               && ! score->getShowGrid() && ! score->getShowGuides()
               && ! score->getShowHints()
               && score->getSnapToGeometry()
               && geoRound != nullptr && geoRound->getToggleState()
               && geoRoundTip != nullptr && geoRoundTip->getSnapToGeometry(),
               "collapse: a session round trip restores the collapsed state, layers and toggles");
        {
            auto* fileFoldRound = dynamic_cast<juce::Button*> (find ("drawingFoldBtn"));
            auto* transportFoldRound = dynamic_cast<juce::Button*> (find ("transportFoldBtn"));
            auto* settingsRound = find ("drawToolBtn0");
            auto* seqBtnRound = find ("seqBtn");
            check (fileFoldRound != nullptr && transportFoldRound != nullptr
                   && settingsRound != nullptr && seqBtnRound != nullptr
                   && ! fileFoldRound->getToggleState()
                   && ! transportFoldRound->getToggleState()
                   && ! settingsRound->isVisible() && ! seqBtnRound->isVisible(),
                   "collapse: a session round trip keeps the toolbar cards folded");
        }

        collapseBtn->setToggleState (false, juce::dontSendNotification);
        collapseBtn->onClick();
        check (! SelfTestAccess::waveEditorVisible (mc)
               && ! SelfTestAccess::envelopeEditorVisible (mc)
               && SelfTestAccess::canvasLayersHidden (mc)
               && ! score->getShowGrid() && ! score->getShowGuides()
               && score->getSnapToGeometry(),
               "collapse: expanding after the round trip restores the cards and leaves the closed editors closed");
        {
            auto* fileFoldRound = dynamic_cast<juce::Button*> (find ("drawingFoldBtn"));
            auto* transportFoldRound = dynamic_cast<juce::Button*> (find ("transportFoldBtn"));
            auto* settingsRound = find ("drawToolBtn0");
            auto* seqBtnRound = find ("seqBtn");
            check (fileFoldRound != nullptr && transportFoldRound != nullptr
                   && settingsRound != nullptr && seqBtnRound != nullptr
                   && fileFoldRound->getToggleState()
                   && transportFoldRound->getToggleState()
                   && settingsRound->isVisible() && seqBtnRound->isVisible(),
                   "collapse: expanding after the round trip restores the toolbar cards");
        }
        waveTog->setToggleState (true, juce::dontSendNotification);
        waveTog->onClick();
        envTog->setToggleState (true, juce::dontSendNotification);
        envTog->onClick();
        check (SelfTestAccess::waveEditorShown (mc)
               && SelfTestAccess::envelopeEditorShown (mc)
               && SelfTestAccess::waveEditorVisible (mc)
               && SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: the Wave and Env toggles restore the editors after the round trip");
        layersBtn->setToggleState (false, juce::dontSendNotification);
        layersBtn->onClick();
        check (! SelfTestAccess::canvasLayersHidden (mc)
               && score->getShowGrid() && score->getShowGuides()
               && ! score->getShowHints() && score->getSnapToGeometry(),
               "collapse: the layers return after the round trip and Hints stays off");

        // a session saved before the four controls existed
        const auto legacy = juce::JSON::parse (
            "{\"showWaveEd\":true,\"showEnvEd\":false,\"showHints\":true}");
        mc.sessionSettingsFromVar (legacy);
        check (! SelfTestAccess::toolsCollapsed (mc)
               && ! SelfTestAccess::canvasLayersHidden (mc)
               && ! collapseBtn->getToggleState() && ! layersBtn->getToggleState()
               && score->getShowGrid() && score->getShowGuides()
               && score->getShowHints()
               && ! score->getSnapToGeometry()
               && geoRound != nullptr && ! geoRound->getToggleState()
               && geoRoundTip != nullptr && ! geoRoundTip->getSnapToGeometry()
               && SelfTestAccess::waveEditorVisible (mc)
               && ! SelfTestAccess::envelopeEditorVisible (mc),
               "collapse: an old session without the collapse fields loads uncollapsed");
        {
            auto* fileFoldOld = dynamic_cast<juce::Button*> (find ("drawingFoldBtn"));
            auto* settingsOld = find ("drawToolBtn0");
            check (fileFoldOld != nullptr && fileFoldOld->getToggleState()
                   && settingsOld != nullptr && settingsOld->isVisible(),
                   "collapse: an old session loads with the toolbar cards expanded");
        }
    }

    check (juce::JSON::toString (mc.pieceToVar()) == piece0
           && mc.undoDepth() == undo0
           && score->getSieveOn() == sieve0
           && score->getSieveM() == sieveM0
           && score->getSieveR() == sieveR0,
           "collapse: the whole suite changes no piece state, undo step or sieve");
}

//==============================================================================
// The snap-UI and its per-band 3-dots.
void upic::runUiSnapChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name)
    { t.check (ok, name); };

    // --- the pure row solver ----------------------------------------------
    {
        const auto all = upic::layout::solveRowOverflow (100, { 30, 30, 30 }, 4, 20);
        check (all.visible.size() == 3 && all.hidden.empty() && all.overflowX < 0,
               "snap: a row that fits has no 3-dot");

        const auto over = upic::layout::solveRowOverflow (70, { 30, 30, 30 }, 4, 20);
        check (over.visible == std::vector<int> { 0 }
               && over.hidden == std::vector<int> { 1, 2 }
               && over.overflowX == 34,
               "snap: the 3-dot reserves its width before the items");

        const auto single = upic::layout::solveRowOverflow (100, { 200 }, 4, 20);
        check (single.visible.empty() && single.hidden == std::vector<int> { 0 }
               && single.overflowX == 0,
               "snap: an oversized item is hidden, never shrunk");

        const auto empty = upic::layout::solveRowOverflow (100, {}, 4, 20);
        check (empty.visible.empty() && empty.hidden.empty() && empty.overflowX < 0,
               "snap: an empty row has no 3-dot");
    }

    auto mcHolder = std::make_unique<MainComponent> (true);
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);
    mc.setVisible (true);

    auto find = [&] (const juce::String& name) -> juce::Component*
    {
        juce::Component* found = nullptr;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            if (found != nullptr) return;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
            {
                auto* child = c.getChildComponent (i);
                if (child == nullptr) continue;
                if (child->getName() == name) { found = child; return; }
                walk (*child);
            }
        };
        walk (mc);
        return found;
    };

    // --- the session setting ----------------------------------------------
    {
        const auto saved = mc.sessionSettingsToVar();
        check (saved.hasProperty ("snapUi") && ! (bool) saved.getProperty ("snapUi", true),
               "snap: the session carries the setting, off by default");

        mc.sessionSettingsFromVar (juce::JSON::parse ("{\"snapUi\":true}"));
        check (SelfTestAccess::snapUiState (mc),
               "snap: the session restores the on setting");

        mc.sessionSettingsFromVar (juce::JSON::parse ("{\"snapUi\":false}"));
        check (! SelfTestAccess::snapUiState (mc),
               "snap: the session restores the off setting");

        mc.sessionSettingsFromVar (juce::JSON::parse ("{\"snapUi\":true}"));
    }

    // --- one 3-dot per band with hidden cards -----------------------------
    mc.setSize (900, 600);
    int visibleBands = 0;
    for (int b = 0; b < 4; ++b)
    {
        auto* btn = find ("bandOverflowBtn_" + juce::String (b));
        if (btn != nullptr && btn->isVisible()) ++visibleBands;
    }
    check (visibleBands >= 1 && visibleBands <= 4,
           "snap: only the bands with hidden cards show a 3-dot");

    int hiddenBand = -1;
    juce::String hiddenCard;
    for (int b = 0; b < 4 && hiddenBand < 0; ++b)
    {
        const auto names = SelfTestAccess::bandHidden (mc, b);
        if (! names.empty())
        {
            hiddenBand = b;
            hiddenCard = names.front();
        }
    }
    check (hiddenBand >= 0 && hiddenCard.isNotEmpty(),
           "snap: a band with a 3-dot lists its hidden cards");
    if (hiddenBand >= 0)
    {
        auto* header = find (hiddenCard + "FoldBtn");
        check (header != nullptr && ! header->isVisible(),
               "snap: a hidden card's header is not drawn");

        const auto piece = juce::JSON::toString (mc.pieceToVar());
        const int undo = mc.undoDepth();
        SelfTestAccess::setBandPin (mc, hiddenBand, hiddenCard);
        check (SelfTestAccess::bandPin (mc, hiddenBand) == hiddenCard,
               "snap: choosing a hidden card pins it to its band");
        check (header != nullptr && header->isVisible(),
               "snap: the pinned card becomes visible again");
        check (juce::JSON::toString (mc.pieceToVar()) == piece
               && mc.undoDepth() == undo,
               "snap: pinning changes no piece state and adds no undo step");
        SelfTestAccess::setBandPin (mc, hiddenBand, {});
    }

    // --- the preset rows keep their default widths ------------------------
    {
        auto* waveBtn = find ("wSine");
        const int wide = waveBtn != nullptr ? waveBtn->getWidth() : 0;
        mc.setSize (600, 700);
        auto* narrowBtn = find ("wSine");
        const int narrow = narrowBtn != nullptr && narrowBtn->isVisible()
                               ? narrowBtn->getWidth() : 0;
        check (wide > 0 && (narrow == 0 || narrow == wide),
               "snap: a visible preset keeps its default width");
        auto* overflow = find ("waveOverflowBtn");
        check (overflow != nullptr && overflow->isVisible(),
               "snap: the waveform row has its own 3-dot when a preset does not fit");
    }

    // --- the score keeps its room in snap mode ----------------------------
    {
        SelfTestAccess::setSnapUi (mc, true);
        const int sizes[4][2] = { { 1280, 800 }, { 900, 600 }, { 640, 480 },
                                  { 460, 360 } };
        for (const auto& sz : sizes)
        {
            mc.setSize (sz[0], sz[1]);
            const auto sb = SelfTestAccess::scoreBounds (mc);
            check (sb.getHeight() >= 100,
                   "snap: the score keeps its height at "
                   + juce::String (sz[0]) + "x" + juce::String (sz[1]));
        }
    }

    // --- one row per band, no 3-dot over a control, uniform widths --------
    {
        SelfTestAccess::setSnapUi (mc, true);
        mc.setSize (1200, 600);

        const std::vector<std::vector<juce::String>> bands = {
            { "transport", "seq", "pages", "drawing", "voice" },
            { "amp", "mod", "ch", "sieve", "tools" },
            { "tempo", "accel", "levels", "material", "magnets",
              "scrub", "drag", "pitch", "grains" },
            { "page", "clock", "status" } };

        bool oneRow = true;
        for (const auto& band : bands)
        {
            int rowY = -1;
            for (const auto& name : band)
            {
                auto* h = find (name + "FoldBtn");
                if (h == nullptr || ! h->isVisible()) continue;
                if (rowY < 0) rowY = h->getY();
                else if (h->getY() != rowY) oneRow = false;
            }
        }
        check (oneRow, "snap: every band keeps one row");

        auto findText = [&] (const juce::String& text) -> juce::Component*
        {
            juce::Component* found = nullptr;
            std::function<void (juce::Component&)> w = [&] (juce::Component& c)
            {
                if (found != nullptr) return;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                {
                    auto* child = c.getChildComponent (i);
                    if (child == nullptr) continue;
                    if (auto* tb = dynamic_cast<juce::TextButton*> (child))
                        if (tb->getButtonText() == text) { found = child; return; }
                    w (*child);
                }
            };
            w (mc);
            return found;
        };

        std::vector<juce::Component*> overflowBtns;
        for (int b = 0; b < 4; ++b)
            if (auto* btn = find ("bandOverflowBtn_" + juce::String (b)))
                if (btn->isVisible()) overflowBtns.push_back (btn);

        std::vector<juce::Component*> controls;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c)
        {
            // A hidden overlay's subtree is not on screen: its own flags stay
            // set even though no ancestor shows it, so skip it whole.
            if (! c.isVisible())
                return;
            for (int i = 0; i < c.getNumChildComponents(); ++i)
            {
                auto* child = c.getChildComponent (i);
                if (child == nullptr) continue;
                const bool interactive = dynamic_cast<juce::Button*> (child) != nullptr
                    || dynamic_cast<juce::ComboBox*> (child) != nullptr
                    || dynamic_cast<juce::Slider*> (child) != nullptr
                    || dynamic_cast<juce::TextEditor*> (child) != nullptr;
                if (interactive && child->isVisible())
                    controls.push_back (child);
                walk (*child);
            }
        };
        walk (mc);

        bool overlapped = false;
        for (auto* ob : overflowBtns)
            for (auto* c : controls)
                if (c != ob && ob->getBounds().intersects (c->getBounds()))
                    overlapped = true;
        check (! overlapped, "snap: no band 3-dot overlaps another control");

        mc.setSize (1920, 1080);
        auto uniformRow = [&] (const std::vector<juce::Component*>& row) -> bool
        {
            int w = 0;
            for (auto* c : row)
            {
                if (c == nullptr || ! c->isVisible()) continue;
                if (w == 0) w = c->getWidth();
                else if (c->getWidth() != w) return false;
            }
            return w > 0;
        };

        const std::vector<juce::Component*> waveRow {
            find ("wSine"), findText ("Saw"), findText ("Sqr"), findText ("Tri"),
            findText ("Noise"), findText ("Smooth"), findText ("Norm"),
            find ("waveAsEnvBtn"), find ("waveFocusBtn") };
        check (uniformRow (waveRow), "snap: the waveform presets share one width");

        const std::vector<juce::Component*> envRow {
            find ("envFlatBtn"), findText ("Perc"), findText ("Swell"),
            findText ("Gate"), findText ("Strings"),
            find ("envAsWaveBtn"), find ("envFocusBtn") };
        check (uniformRow (envRow), "snap: the envelope presets share one width");

        const std::vector<juce::Component*> waveBank {
            find ("waveNewBtn"), find ("waveDupBtn"), find ("waveRenameBtn"),
            find ("waveDelBtn"), find ("waveUniqueBtn"), find ("wavePublishBtn") };
        check (uniformRow (waveBank), "snap: the waveform bank commands share one width");

        const std::vector<juce::Component*> envBank {
            find ("envNewBtn"), find ("envDupBtn"), find ("envRenameBtn"),
            find ("envDelBtn"), find ("envUniqueBtn"), find ("envPublishBtn") };
        check (uniformRow (envBank), "snap: the envelope bank commands share one width");

        // The shortest window has no card height left after the score and
        // editors' minimums; that is a physical limit, not a lost access
        // point the layout can avoid.
        mc.setSize (460, 600);
        int visibleDots = 0;
        visibleDots = 0;
        for (int b = 0; b < 4; ++b)
            if (auto* btn = find ("bandOverflowBtn_" + juce::String (b)))
                if (btn->isVisible()) ++visibleDots;
        check (visibleDots == 4, "snap: every band keeps its 3-dot at a narrow width");
    }

    // --- the tab strip's own 3-dot for the view toggles --------------------
    {
        SelfTestAccess::setSnapUi (mc, true);
        mc.setSize (1280, 800);
        auto* tabOverflowWide = find ("tabOverflowBtn");
        check (tabOverflowWide != nullptr && ! tabOverflowWide->isVisible()
               && SelfTestAccess::tabHidden (mc).empty(),
               "snap: the tab strip has no 3-dot when every view toggle fits");

        auto findText = [&] (const juce::String& text) -> juce::Component*
        {
            juce::Component* found = nullptr;
            std::function<void (juce::Component&)> w = [&] (juce::Component& c)
            {
                if (found != nullptr) return;
                for (int i = 0; i < c.getNumChildComponents(); ++i)
                {
                    auto* child = c.getChildComponent (i);
                    if (child == nullptr) continue;
                    if (auto* tb = dynamic_cast<juce::TextButton*> (child))
                        if (tb->getButtonText() == text) { found = child; return; }
                    w (*child);
                }
            };
            w (mc);
            return found;
        };
        const std::vector<juce::String> toggleNames { "Arcs", "Workspace",
                                                      "Wave", "Env", "Hints" };
        std::vector<juce::Component*> toggles;
        for (const auto& n : toggleNames)
        {
            juce::Component* c = n == "Arcs" ? find ("arcListBtn")
                                : n == "Workspace" ? find ("workspaceBtn")
                                : findText (n);
            toggles.push_back (c);
        }
        std::vector<int> wideWidths;
        for (auto* c : toggles) wideWidths.push_back (c != nullptr ? c->getWidth() : 0);

        mc.setSize (460, 600);
        auto* tabOverflow = find ("tabOverflowBtn");
        const auto hiddenTabs = SelfTestAccess::tabHidden (mc);
        check (tabOverflow != nullptr && tabOverflow->isVisible()
               && ! hiddenTabs.empty(),
               "snap: the tab strip has its own 3-dot when a view toggle does not fit");

        // At 460 dp the material tabs fit; the hidden cells are the view
        // toggles, and the strip's list is exactly the hidden ones.
        bool listMatches = std::find (hiddenTabs.begin(), hiddenTabs.end(),
                                      juce::String ("Arcs")) != hiddenTabs.end()
                        && std::find (hiddenTabs.begin(), hiddenTabs.end(),
                                      juce::String ("Workspace")) != hiddenTabs.end();
        for (size_t i = 0; i < toggles.size(); ++i)
        {
            const bool listed = std::find (hiddenTabs.begin(), hiddenTabs.end(),
                                           toggleNames[i]) != hiddenTabs.end();
            if (toggles[i] == nullptr || toggles[i]->isVisible() == listed)
                listMatches = false;
        }
        check (listMatches,
               "snap: the tab strip's 3-dot lists the view toggles that are hidden");

        bool widthsKept = wideWidths[4] > 0;
        for (size_t i = 0; i < toggles.size(); ++i)
            if (toggles[i] != nullptr && toggles[i]->isVisible()
                && (wideWidths[i] <= 0 || toggles[i]->getWidth() != wideWidths[i]))
                widthsKept = false;
        check (widthsKept,
               "snap: a visible view toggle keeps its default width in the tab strip");

        // Invoking a hidden toggle from the 3-dot is view state only.
        auto waveIdx = [&] () -> int
        {
            const auto h = SelfTestAccess::tabHidden (mc);
            for (size_t i = 0; i < h.size(); ++i)
                if (h[i] == "Wave") return (int) i;
            return -1;
        };
        const int waveIndex = waveIdx();
        bool invokedOk = false;
        if (waveIndex >= 0)
        {
            const auto piece = juce::JSON::toString (mc.pieceToVar());
            const int undo = mc.undoDepth();
            const bool wasShown = SelfTestAccess::waveEditorShown (mc);
            SelfTestAccess::invokeTabHidden (mc, waveIndex);
            const bool flipped = SelfTestAccess::waveEditorShown (mc) != wasShown;
            const bool clean = juce::JSON::toString (mc.pieceToVar()) == piece
                               && mc.undoDepth() == undo;
            const int restoreIndex = waveIdx();
            if (restoreIndex >= 0) SelfTestAccess::invokeTabHidden (mc, restoreIndex);
            invokedOk = flipped && clean
                        && SelfTestAccess::waveEditorShown (mc) == wasShown;
        }
        check (invokedOk,
               "snap: choosing a hidden view toggle from the tab strip's 3-dot is view state only");
    }

    // --- the score row and the off path -----------------------------------
    {
        mc.setSize (500, 800);
        auto* scoreOverflow = find ("viewOverflowBtn");
        check (scoreOverflow != nullptr && scoreOverflow->isVisible(),
               "snap: the score view bar has its own 3-dot when it is narrow");

        SelfTestAccess::setSnapUi (mc, false);
        check (! SelfTestAccess::snapUiState (mc),
               "snap: the setting can be turned off");
        bool anyBand = false;
        for (int b = 0; b < 4; ++b)
            if (auto* btn = find ("bandOverflowBtn_" + juce::String (b)))
                if (btn->isVisible()) anyBand = true;
        check (! anyBand, "snap: the off path hides every band 3-dot");
        auto* tabOverflowOff = find ("tabOverflowBtn");
        check (tabOverflowOff == nullptr || ! tabOverflowOff->isVisible(),
               "snap: the off path hides the tab strip's 3-dot");
    }
}
