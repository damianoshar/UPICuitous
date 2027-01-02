#include "MainComponent.h"
#include "ApplicationAudio.h"
#include "TextTheme.h"   // R5.24: the app's text, at an edge of its own
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "WindowTheme.h" // P8: the window's own backdrop and its toolbar cards
#include "CardLayoutEngine.h"
#include "BottomLayoutEngine.h"
#include "OverlayLayoutEngine.h"
#include "UiMetrics.h"
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
#include "LabWorkspace.h"
#endif
#include "WaveformShapes.h"   // D16: the wave cycle's shapes and partials
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <iterator>

//==============================================================================
// The layout: where every control sits, and how the window is painted.

bool MainComponent::sessionSettingsPersistent = false;

namespace
{
    // The engines speak in plain rectangles; the widgets speak in JUCE's.
    upic::layout::Rect toEngineRect (const juce::Rectangle<int>& r) noexcept
    {
        return { r.getX(), r.getY(), r.getWidth(), r.getHeight() };
    }

    juce::Rectangle<int> toJuceRect (const upic::layout::Rect& r) noexcept
    {
        return { r.x, r.y, r.w, r.h };
    }

    // F5: the session settings live beside the app's other preferences. The
    // selftest never enables this, so the checks do not touch the user's
    // file; Main.cpp turns it on for the app.
    juce::ApplicationProperties& sessionProperties()
    {
        static juce::ApplicationProperties props;
        static bool initialised = false;
        if (! initialised)
        {
            juce::PropertiesFile::Options o;
            o.applicationName = "UPICuitous";
            o.folderName = "UPICuitous";
            o.filenameSuffix = "settings";
            o.osxLibrarySubFolder = "Application Support";
            props.setStorageParameters (o);
            initialised = true;
        }
        return props;
    }
}

void MainComponent::setSessionSettingsPersistent (bool on)
{
    sessionSettingsPersistent = on;
}

void MainComponent::saveSessionSettings() const
{
    if (! sessionSettingsPersistent) return;
    if (auto* s = sessionProperties().getUserSettings())
    {
        s->setValue ("session", juce::JSON::toString (sessionSettingsToVar()));
        sessionProperties().saveIfNeeded();
    }
}

void MainComponent::loadSessionSettings()
{
    if (! sessionSettingsPersistent) return;
    if (auto* s = sessionProperties().getUserSettings())
    {
        const auto text = s->getValue ("session");
        if (text.isNotEmpty())
            sessionSettingsFromVar (juce::JSON::parse (text));
    }
}

//==============================================================================
// UPIC-278: the device choices.
//
// The audio device and the MIDI input are remembered now, so a restart does
// not cost the two choices again. They live in the same store as the session
// settings (one file, one place to look), under their own key: "devices".
//
// The store is only read and written when the persistence is on - the app
// turns it on (Source/Main.cpp), the selftest and the plugin never do. A
// saved device is therefore never opened by the checks.

juce::var MainComponent::deviceChoiceToVar() const
{
    return upic::device_settings::choiceToVar (currentDeviceChoice());
}

upic::device_settings::Choice MainComponent::currentDeviceChoice() const
{
    upic::device_settings::Choice choice;

    if (standaloneAudioHost != nullptr)
    {
        const auto audio = standaloneAudioHost->currentChoice();
        choice.type   = audio.type;
        choice.output = audio.output;
        choice.input  = audio.input;
    }

    // The MIDI device is remembered by its identifier, not by its name (two
    // devices can share a name, and a name can change).
    choice.midiInput = applicationAudio->midi.openDeviceId();
    return choice;
}

void MainComponent::applyDeviceChoice (const upic::device_settings::Choice& choice)
{
    // The audio device: the platform's own state, resolved against what is
    // plugged in now. The state waits for the device to open - the saved
    // device must be the one that opens.
    if (standaloneAudioHost != nullptr)
    {
        if (auto state = standaloneAudioHost->stateForChoice (choice))
            pendingDeviceState = std::move (state);
    }

    // The MIDI input: by its identifier. A device that is gone is simply not
    // opened (the hub says so and the list shows None).
    if (choice.midiInput.isNotEmpty())
        applicationAudio->midi.open (choice.midiInput);
}

void MainComponent::loadDeviceChoice()
{
    // The selftest never enables the persistence, so the store is not read
    // there: a saved device must never be opened by the checks.
    if (! sessionSettingsPersistent) return;

    if (auto* s = sessionProperties().getUserSettings())
    {
        const auto text = s->getValue ("devices");
        if (text.isNotEmpty())
            applyDeviceChoice (upic::device_settings::choiceFromVar (juce::JSON::parse (text)));
    }
}

void MainComponent::saveDeviceChoice() const
{
    if (! sessionSettingsPersistent) return;

    const auto choice = currentDeviceChoice();
    if (upic::device_settings::isEmpty (choice)) return;   // nothing worth writing

    if (auto* s = sessionProperties().getUserSettings())
    {
        s->setValue ("devices", juce::JSON::toString (upic::device_settings::choiceToVar (choice)));
        sessionProperties().saveIfNeeded();
    }
}

//==============================================================================
// P11: the theme preference.
//
// The theme lives in the same store as the session and the device choices,
// under its own key: "theme". The value is the theme's preference name
// ("modern" or "historical"). The store is only read and written when the
// persistence is on, exactly like the device choices.

upic::theme_registry::ThemeId MainComponent::currentThemeChoice() const
{
    return upic::theme_registry::activeId();
}

void MainComponent::loadThemeChoice()
{
    if (! sessionSettingsPersistent) return;

    if (auto* s = sessionProperties().getUserSettings())
    {
        const auto name = s->getValue ("theme");
        if (name.isNotEmpty())
            upic::theme_registry::setTheme (
                upic::theme_registry::themeIdFromName (name.toRawUTF8()));
    }
}

void MainComponent::saveThemeChoice() const
{
    if (! sessionSettingsPersistent) return;

    if (auto* s = sessionProperties().getUserSettings())
    {
        s->setValue ("theme", upic::theme_registry::themeIdName (
                                  upic::theme_registry::activeId()));
        sessionProperties().saveIfNeeded();
    }
}

void MainComponent::selectTheme (upic::theme_registry::ThemeId id)
{
    upic::theme_registry::setTheme (id);
    saveThemeChoice();

    // The theme is view state: the paint-time readers and the controls'
    // fonts follow the active theme, and the layout re-measures the captions
    // in the new type. Nothing here touches the piece, the model, the undo
    // history or the audio.
    sendLookAndFeelChange();
    resized();
    repaint();

    flash (id == upic::theme_registry::ThemeId::historical
               ? "Theme: Historical (illustrative)"
               : "Theme: Modern");
}

juce::var MainComponent::sessionSettingsToVar() const
{
    auto* o = new juce::DynamicObject();
    o->setProperty ("showWaveEd", showWaveEd);
    o->setProperty ("showEnvEd", showEnvEd);
    o->setProperty ("showHints", showHints);
#if GUERRERO_INTEGRATION
    o->setProperty ("workbenchSidebarWidth", workbenchSidebarWidthSetting);
    o->setProperty ("workbenchSidebarOpen", workbenchSidebarOpen);
    o->setProperty ("generatorSidebarWidth", generatorSidebarWidthSetting);
    o->setProperty ("generatorSidebarOpen", generatorSidebarOpen);
#endif
    // The collapse controls' state: the toolbar cards' collapsed flag and
    // the canvas layers. The editors are the showWaveEd/showEnvEd toggles'
    // own state above.
    o->setProperty ("toolsCollapsed", toolsCollapsed);
    o->setProperty ("canvasLayersHidden", canvasLayersHidden);
    o->setProperty ("snapUi", snapUi);
    // D7: the geometry magnet quick toggle is a session view preference.
    o->setProperty ("snapToGeometry", score.getSnapToGeometry());
    o->setProperty ("intensityDisplay", intensityDisplayBtn.getToggleState());
    o->setProperty ("liveAudition", liveAuditionBtn.getToggleState());
    // U8: the band's decline is a view preference, and it is read from the
    // workspace, which is where the room is actually decided.
    o->setProperty ("pieceBand", workspace.getBandShown());
    // U8: and its voice, read from the same place for the same reason - the strip
    // is where the silence is kept, not the button.
    o->setProperty ("pieceVoice", workspace.getBandSpoken());
    auto* reference = new juce::DynamicObject();
    reference->setProperty ("enabled", referenceLayer.onionEnabled);
    reference->setProperty ("source", (int) referenceLayer.source);
    reference->setProperty ("pageId", referenceLayer.pageId);
    reference->setProperty ("opacity", referenceLayer.opacity);
    o->setProperty ("referenceLayer", juce::var (reference));
    // F4: the focus view is session state too (never piece state).
    o->setProperty ("focus", (int) focusedPanel);
    // D2: the Shape tool's options are view preferences, not piece state.
    o->setProperty ("shapeKind", (int) score.getShapeSettings().kind);
    o->setProperty ("shapeCycles", score.getShapeSettings().cycles);
    o->setProperty ("shapePhase", score.getShapeSettings().phase);
    o->setProperty ("shapeSeed", score.getShapeSettings().seed);
    o->setProperty ("shapeWalkStep", score.getShapeSettings().walkStep);
    o->setProperty ("shapeDirection", score.getShapeSettings().direction);
    // D4: the symmetry and harmonic brush options are view preferences too.
    o->setProperty ("symmetryMode", (int) score.getSymmetrySettings().mode);
    o->setProperty ("symmetryCustomAxis", score.getSymmetrySettings().customAxis);
    o->setProperty ("symmetryAxisTime", score.getSymmetrySettings().axisTime);
    o->setProperty ("symmetryAxisPitch", score.getSymmetrySettings().axisPitch);
    o->setProperty ("symmetryIntervals", juce::String (upic::symmetry::intervalText (
        score.getSymmetrySettings().intervals)));
    // D5: the stamp and repeat brush options are view preferences too.
    o->setProperty ("stampSpacingMode", (int) score.getStampSettings().spacingMode);
    o->setProperty ("stampSpacingSeconds", score.getStampSettings().spacingSeconds);
    o->setProperty ("stampSpacingSteps", score.getStampSettings().spacingSteps);
    o->setProperty ("stampFollowPitch", score.getStampSettings().followPitch);
    o->setProperty ("stampMaxCopies", score.getStampSettings().maxCopies);
    auto* g = new juce::DynamicObject();
    for (const auto& kv : groupLevels)
        g->setProperty (kv.first, (int) kv.second);
    o->setProperty ("groups", juce::var (g));
    return juce::var (o);
}

void MainComponent::sessionSettingsFromVar (const juce::var& v)
{
    if (! v.isObject()) return;
    showWaveEd = (bool) v.getProperty ("showWaveEd", true);
    showEnvEd  = (bool) v.getProperty ("showEnvEd", true);
    showHints  = (bool) v.getProperty ("showHints", true);
#if GUERRERO_INTEGRATION
    workbenchSidebarWidthSetting = juce::jlimit (
        0, upic::ui_metrics::surfaces::workbenchSidebarMaxWidth,
        (int) v.getProperty ("workbenchSidebarWidth", 0));
    workbenchSidebarOpen = (bool) v.getProperty ("workbenchSidebarOpen", false);
    generatorSidebarWidthSetting = juce::jlimit (
        0, upic::ui_metrics::surfaces::generatorSidebarMaxWidth,
        (int) v.getProperty ("generatorSidebarWidth", 0));
    generatorSidebarOpen = (bool) v.getProperty ("generatorSidebarOpen", false);
#endif
    toolsCollapsed = (bool) v.getProperty ("toolsCollapsed", false);
    collapsedExpandedGroups.clear();
    canvasLayersHidden = (bool) v.getProperty ("canvasLayersHidden", false);
    snapUi = (bool) v.getProperty ("snapUi", false);
    waveTog.setToggleState (showWaveEd, juce::dontSendNotification);
    envTog.setToggleState (showEnvEd, juce::dontSendNotification);
    hintsTog.setToggleState (showHints, juce::dontSendNotification);
    collapseToolsBtn.setToggleState (toolsCollapsed, juce::dontSendNotification);
    hideLayersBtn.setToggleState (canvasLayersHidden, juce::dontSendNotification);
    applyCanvasLayers();
    // D7: snap to geometry (the default keeps an old session grid-only).
    setSnapToGeometryUi ((bool) v.getProperty ("snapToGeometry", false));
    intensityDisplayBtn.setToggleState ((bool) v.getProperty ("intensityDisplay", false), juce::dontSendNotification);
    liveAuditionBtn.setToggleState ((bool) v.getProperty ("liveAudition", false), juce::dontSendNotification);
    applyDrawingFeedback();
    // U8: remembered decline. The default is shown, so a session written before
    // the band existed keeps the band rather than losing it to an absent key.
    pieceBandBtn.setToggleState ((bool) v.getProperty ("pieceBand", true), juce::dontSendNotification);
    applyBandVisibility();
    // U8: the voice is on unless this session said otherwise, and its default is the
    // band's own - a session written before the switch existed keeps speaking.
    pieceVoiceBtn.setToggleState ((bool) v.getProperty ("pieceVoice", true), juce::dontSendNotification);
    applyBandVoice();
    const auto reference = v.getProperty ("referenceLayer", {});
    referenceLayer.onionEnabled = (bool) reference.getProperty ("enabled", false);
    referenceLayer.source = (upic::score_render::ReferenceLayer::Source)
        juce::jlimit (0, 2, (int) reference.getProperty ("source", 0));
    referenceLayer.pageId = juce::jlimit (0, upic::limits::kMaxItemId, (int) reference.getProperty ("pageId", 0));
    const double onionOpacity = (double) reference.getProperty ("opacity", 0.25);
    referenceLayer.opacity = std::isfinite (onionOpacity) ? (float) juce::jlimit (0.0, 1.0, onionOpacity) : 0.25f;
    repaintReferenceLayers();
    focusedPanel = (FocusPanel) juce::jlimit (0, 3,
                                (int) v.getProperty ("focus", 0));
    updateFocusButtons();

    // D2: the Shape tool's options (the defaults keep an old session).
    upic::draw_shapes::ShapeSettings shape;
    shape.kind = (upic::draw_shapes::Kind) juce::jlimit (
        0, (int) upic::draw_shapes::Kind::count - 1,
        (int) v.getProperty ("shapeKind", (int) shape.kind));
    shape.cycles = (double) v.getProperty ("shapeCycles", shape.cycles);
    shape.phase = (double) v.getProperty ("shapePhase", shape.phase);
    shape.seed = (int) v.getProperty ("shapeSeed", shape.seed);
    shape.walkStep = (double) v.getProperty ("shapeWalkStep", shape.walkStep);
    shape.direction = (int) v.getProperty ("shapeDirection", shape.direction);
    score.setShapeSettings (shape);
    toolOptionsPopup.setSettings (score.getShapeSettings());

    // D4: the symmetry and harmonic brush options (the defaults keep an old
    // session).
    upic::symmetry::SymmetrySettings sym;
    sym.mode = (upic::symmetry::Mode) juce::jlimit (
        0, (int) upic::symmetry::Mode::count - 1,
        (int) v.getProperty ("symmetryMode", (int) sym.mode));
    sym.customAxis = (bool) v.getProperty ("symmetryCustomAxis", sym.customAxis);
    sym.axisTime = (double) v.getProperty ("symmetryAxisTime", sym.axisTime);
    sym.axisPitch = (double) v.getProperty ("symmetryAxisPitch", sym.axisPitch);
    {
        const auto iv = v.getProperty ("symmetryIntervals", juce::var());
        if (auto* arr = iv.getArray())
        {
            std::vector<int> list;
            for (const auto& e : *arr) list.push_back ((int) e);
            sym.intervals = upic::symmetry::normaliseIntervals (list);
        }
        else
        {
            sym.intervals = upic::symmetry::parseIntervals (iv.toString().toStdString());
        }
    }
    score.setSymmetrySettings (sym);
    toolOptionsPopup.setSymmetrySettings (score.getSymmetrySettings());

    // D5: the stamp and repeat brush options (the defaults keep an old
    // session).
    upic::stamp::StampSettings stamp;
    stamp.spacingMode = (upic::stamp::SpacingMode) juce::jlimit (
        0, (int) upic::stamp::SpacingMode::count - 1,
        (int) v.getProperty ("stampSpacingMode", (int) stamp.spacingMode));
    stamp.spacingSeconds = (double) v.getProperty ("stampSpacingSeconds", stamp.spacingSeconds);
    stamp.spacingSteps = (int) v.getProperty ("stampSpacingSteps", stamp.spacingSteps);
    stamp.followPitch = (bool) v.getProperty ("stampFollowPitch", stamp.followPitch);
    stamp.maxCopies = (int) v.getProperty ("stampMaxCopies", stamp.maxCopies);
    score.setStampSettings (stamp);
    toolOptionsPopup.setStampSettings (score.getStampSettings());
    groupLevels.clear();
    if (auto* g = v.getProperty ("groups", juce::var()).getDynamicObject())
        for (const auto& p : g->getProperties())
        {
            // The old three-level fold (expanded 0, compact 1, hidden 2)
            // is read as the two-level disclosure: the compact and the
            // hidden levels both mean "collapsed".
            const int raw = (int) p.value;
            groupLevels[p.name.toString()] =
                (raw == (int) GroupLevel::expanded) ? GroupLevel::expanded
                                                    : GroupLevel::collapsed;
        }
    resized();
}

//==============================================================================
// F4 (2026-11-17): the focus views.
//
// A focus view maximises one panel. The permanent strip (Menu, Play/Stop and
// the tool) stays; Restore, every group card and every other panel go.
// Nothing about the model's view state is touched: the panel sizes, the
// scroll positions and the zoom levels are the same when the focus is left,
// because the layout is computed from the same inputs again.
void MainComponent::updateFocusButtons()
{
    auto set = [] (juce::TextButton& b, bool on, const juce::String& what)
    {
        b.setButtonText (on ? "Exit" : "Focus");
        b.setTooltip (on ? "Leave the focus view"
                          : "Maximise the " + what + " (and restore it)");
    };
    set (scoreFocusBtn, focusedPanel == FocusPanel::score, "score");
    set (waveFocusBtn,  focusedPanel == FocusPanel::wave,  "wavetable");
    set (envFocusBtn,   focusedPanel == FocusPanel::env,   "envelope");
}

void MainComponent::setFocusedPanel (FocusPanel p)
{
    if (focusedPanel == p) return;
    focusedPanel = p;
    updateFocusButtons();
    resized();
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    // Space is the transport's play/stop, as in every DAW. A stopped
    // transport starts; a playing or starting one stops; one that is fading
    // out (Stopping) resumes, exactly as the Play button does. A handled key
    // returns true so it does not bubble further.
    if (key.getKeyCode() == juce::KeyPress::spaceKey
        && ! key.getModifiers().isAnyModifierKeyDown())
    {
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
        // Phase 3: the laboratory workspace owns the transport while it is
        // the active workspace. Space must not start the Performance
        // transport behind it (Phase 4 routes it to the lab's host adapter).
        if (activeWorkspace == Workspace::lab)
            return false;
#endif
        if (transportActive() && ! applicationAudio->transportMachine.stopping())
            stopPlayback();
        else
            startPlayback();
        return true;
    }

    if (key.getKeyCode() != juce::KeyPress::escapeKey)
        return false;

#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // The lab workspace (and the workbench opened above it) handles Escape
    // inside itself; the Performance focus view is not on screen.
    if (activeWorkspace == Workspace::lab)
        return false;
#endif

    // A modal overlay or a value editor owns Escape; its own cancel path
    // must run before the focus view sees the key.
    if (audioOverlay.isVisible() || settingsOverlay.isVisible()
        || clearOverlay.isVisible())
        return false;

    // D2: the tool options card is an overlay too.
    if (toolOptionsPopup.isVisible())
    {
        closeToolOptions();
        return true;
    }

    // D16: the waveform tools card closes the same way.
    if (waveToolsPopup.isVisible())
    {
        closeWaveTools();
        return true;
    }

    // D17: the envelope tools card too.
    if (envToolsPopup.isVisible())
    {
        closeEnvTools();
        return true;
    }

    // P5: the hints drawer is an overlay too - Escape closes it.
    if (hintsDrawer.isVisible())
    {
        hintsDrawer.onDismiss();
        return true;
    }

    if (focusedPanel == FocusPanel::none)
        return false;

    if (auto* focused = juce::Component::getCurrentlyFocusedComponent())
    {
        if (focused != this && ! isParentOf (focused))
            return false;
        if (dynamic_cast<juce::TextEditor*> (focused) != nullptr)
            return false;
    }

    setFocusedPanel (FocusPanel::none);
    return true;
}

//==============================================================================
// F6: the numeric edit of the selected point.
//
// The fields move the selection through the same mutation path as a drag,
// and the whole edit is one undo transaction - so the undo stack and the
// model revision see it exactly as they see a drag.
void MainComponent::editSelectionTime (double tSec)
{
    beginEdit ("Move the point");
    const bool ok = score.setSelectionTime (tSec);
    if (! ok) { endEdit(); return; }
    endEdit();
    refreshPointFields();
}

void MainComponent::editSelectionFreq (double hz)
{
    beginEdit ("Tune the point");
    const bool ok = score.setSelectionFreq (hz);
    if (! ok) { endEdit(); return; }
    endEdit();
    refreshPointFields();
}

void MainComponent::refreshPointFields()
{
    double t = 0.0, f = 0.0;
    const bool has = score.selectionAnchor (t, f);
    viewBar.setPointFields (has, t, f);
}

MainComponent::GroupLevel MainComponent::groupLevelFor (const juce::String& group) const
{
    const auto it = groupLevels.find (group);
    return it != groupLevels.end() ? it->second : GroupLevel::expanded;
}

void MainComponent::setGroupLevel (const juce::String& group, GroupLevel level)
{
    groupLevels[group] = level;
    resized();
}

void MainComponent::restoreAllGroups()
{
    // Restore is the way back from every view hide: Collapse's cards (while
    // Collapse is on it overrides every card's fold level, so it has to be
    // cleared or the cards would stay folded), Layers' guide layers, the
    // envelope and waveform panels Panels puts away, and the per-card fold
    // levels.
    if (toolsCollapsed)
        setToolsCollapsed (false);
    collapsedExpandedGroups.clear();
    if (canvasLayersHidden)
        setCanvasLayersHidden (false);
    groupLevels.clear();
    showWaveEd = true;
    showEnvEd  = true;
    waveTog.setToggleState (true, juce::dontSendNotification);
    envTog.setToggleState  (true, juce::dontSendNotification);
    resized();
}

juce::ToggleButton* MainComponent::ensureGroupToggle (const juce::String& group)
{
    const auto it = groupToggles.find (group);
    if (it != groupToggles.end()) return it->second.get();

    auto b = std::make_unique<juce::ToggleButton>();
    b->setName (group + "FoldBtn");
    b->setButtonText (groupCaption (group));
    // P6: the accessibility name is the caption the user reads, not the
    // shell's own key ("amp" reads as "Amplitude").
    b->setTitle (groupCaption (group));
    b->setTooltip ("Show or hide the " + groupCaption (group).toLowerCase()
                   + " controls");
    // P6: a group's header is a disclosure - it draws a chevron and the
    // group's title. The File and the Sieve headers match the icon table
    // by their captions, and that no longer turns them into icon plates.
    upic::buttonIcons::declareToggleRole (*b,
        upic::ui_metrics::control_roles::disclosure,
        "the group's controls are shown", "the group's controls are hidden");
    // P10: a group's header toggle is its section's surface role.
    upic::buttonIcons::declareSurfaceRole (*b,
        upic::ui_metrics::surface_roles::section);
    b->onClick = [this, group]
    {
        if (toolsCollapsed)
        {
            // A click on a folded card's header while Collapse is on opens
            // only that card: the other cards stay folded and the user's
            // own fold levels are untouched. A second click folds it back.
            if (collapsedExpandedGroups.erase (group) == 0)
                collapsedExpandedGroups.insert (group);
            resized();
            return;
        }
        const auto cur = groupLevelFor (group);
        setGroupLevel (group, cur == GroupLevel::expanded ? GroupLevel::collapsed
                                                          : GroupLevel::expanded);
    };
    auto* raw = b.get();
    groupToggles[group] = std::move (b);
    addAndMakeVisible (*raw);
    return raw;
}

juce::String MainComponent::groupCaption (const juce::String& group)
{
    // F5: the caption of a group's disclosure toggle. The scrub section
    // keeps the reference archive's wording ("Scrub settings").
    //
    // P6: the captions are sentence case and every group's name is
    // spelled out - the shell's own keys ("amp", "mod", "ch", "seq") are
    // not user-facing words.
    if (group == "scrub")  return "Scrub settings";
    if (group == "transport") return "Transport";
    if (group == "pages")  return "Pages";
    if (group == "file")   return "File";
    if (group == "drawing") return "Drawing tools";
    if (group == "tempo")  return "Tempo";
    if (group == "clock")  return "Clock";
    if (group == "voice")  return "Voice";
    if (group == "levels") return "Levels";
    if (group == "pitch")  return "Pitch";
    if (group == "grains") return "Grains";
    if (group == "material") return "Material";
    if (group == "sieve")  return "Sieve";
    if (group == "magnets") return "Magnets";
    if (group == "page")   return "Page";
    if (group == "accel")  return "Acceleration";
    if (group == "tools")  return "Generator";
    if (group == "drag")   return "Drag";
    if (group == "status") return "Status";
    if (group == "amp")    return "Amplitude";
    if (group == "mod")    return "Modulation";
    if (group == "ch")     return "Channels";
    if (group == "seq")    return "Sequences";
    return group;
}

void MainComponent::buildScoreArea()
{
    // --- score ---
    addAndMakeVisible(score);
    score.setName("score");
    timeLab.setName("timeLab");
    waveEd.setName("waveEd");
    envEd.setName("envEd");

    // --- F6 (2026-11-17): the score's view bar ---
    // The view commands, the Fine drawing toggle, the live readout and the
    // numeric edit of the selected point.
    addAndMakeVisible (viewBar);
    viewBar.zoomInBtn.setName ("zoomInBtn");
    viewBar.zoomOutBtn.setName ("zoomOutBtn");
    viewBar.fitBtn.setName ("fitBtn");
    viewBar.fitSelBtn.setName ("fitSelBtn");
    viewBar.resetBtn.setName ("resetZoomBtn");
    viewBar.fineBtn.setName ("fineBtn");
    viewBar.readoutLab.setName ("readoutLab");
    viewBar.timeEdit.setName ("pointTimeEdit");
    viewBar.freqEdit.setName ("pointFreqEdit");
    viewBar.onZoomIn  = [this]{ score.zoomIn(); };
    viewBar.onZoomOut = [this]{ score.zoomOut(); };
    viewBar.onFit     = [this]{ score.fitPage(); };
    viewBar.onFitSel  = [this]{ score.fitSelection(); };
    viewBar.onReset   = [this]{ score.resetZoom(); };
    viewBar.onFineToggle = [this]{
        score.setFineDrawing (! score.getFineDrawing());
        viewBar.setFineState (score.getFineDrawing());
    };
    viewBar.onTimeEdit = [this] (double seconds){ editSelectionTime (seconds); };
    viewBar.onFreqEdit = [this] (double hz){ editSelectionFreq (hz); };
    score.onCursorMove = [this] (double tSec, double fHz){ viewBar.setReadout (tSec, fHz); };
    score.onViewChanged = [this]{ refreshPointFields(); };
    viewBar.setFineState (score.getFineDrawing());

    // every editor mutates the same model the timer copies into the audio
    // snapshot, so they all share the message-thread model lock
    score.setModelLock(&dataLock);
    waveEd.setModelLock(&dataLock);
    envEd.setModelLock(&dataLock);
    waveEd.setOnEditStart([this]{
        // v1.33.4 (L15, part 2): the undo transaction - the state from
        // before the wavetable is edited (the fork of the selection
        // included). A refusal (a read-only tab) drops the transaction.
        beginEdit ("Edit the wavetable");
        if (! prepareWaveEdit())
        {
            endEdit();
            return false;
        }
        return true;
    });
    waveEd.setOnEditEnd([this]{ endEdit(); });
    // M5: the material's trim (the loop region) is dragged in the material
    // view. It is an edit of its own: the undo transaction, the end of it,
    // and the model's publication.
    waveEd.setOnSampleEditStart([this]{
        beginEdit ("Trim the material");
        return true;
    });
    waveEd.setOnSampleEditEnd([this]{
        endEdit();
        // WP7: a trim changes the material that was analysed. Close the
        // captured extraction source before the new snapshot is published,
        // so no preview or save can use the old region.
        invalidateSampleExtractSource();
        // the trimmed material is a different length
        if (document.selection().sampleSlot >= 0 && document.selection().sampleSlot < (int) sampleSlots.size())
        {
            const auto& slot = sampleSlots[(size_t) document.selection().sampleSlot];
            score.sampleDurations[slot.id] = slot.durationSec();
        }
        publishModelSnapshot();
        updateSampleView();
    });
    waveEd.setOnSampleChanged([this]{ markModelChanged(); });
    // v1.18: the audio thread owns the playhead while playing; the editor
    // draws the published value and asks the audio thread to move on scrub
    score.setPlayheadSource(
        [this]{ return transportActive()
                        ? applicationAudio->playheadPublished.load(std::memory_order_relaxed)
                        : playheadSec; },
        [this](double t){ seekPlayhead(t); });
    score.onScrubPreview = [this](double t){ handleScrubPreview (t); };
    score.onScrubFreezeStart = [this](double t){
        if (scrubAudition)
            claimScrubFreezeRoute (t);
    };
    score.onScrubFreezeStop = [this](){
        updateScrubFreezeStop (juce::Time::getMillisecondCounterHiRes()
                               + (double) applicationAudio->scrubTailMs.load (std::memory_order_relaxed));
    };
    score.onScrubFreezeCancel = [this](){
        cancelScrubFreezeRoute();
        waveEd.setPlayhead(-1.0);
    };
    score.onScrubDragRelease = [](double /*t*/){
        // intentionally no-op: releasing a drag does not start playback
    };
    score.onSelect = [this](int id){ syncControlsToArc(id); updateStatus(); refreshPointFields(); };
    // v1.33.4 (H13): the editor refuses an edit that the piece format
    // cannot hold and says why.
    score.onNotice = [this](const juce::String& m){ flash (m); };
    wireDrawingFeedback (score);
    // v1.33.4 (M22): a drag edits the model in place. The light hook marks
    // the model as changed so it is counted; L2 also publishes the live drag
    // immediately when the voice is audible while dragging (no 33 ms timer
    // wait), and marks the snapshot continuous so the audio swaps the model
    // without a fade/reset. With mute-while-dragging the publish waits for
    // the release, and the audio gate keeps the score silent meanwhile.
    score.onModelEdited = [this]{
        markModelChanged();
        smoothGestureEdit = true;
        if (! (applicationAudio->muteWhileDragging.load (std::memory_order_relaxed)
               && applicationAudio->arcEditing.load (std::memory_order_relaxed)))
            publishModelSnapshot (true);
    };
    score.onArcEditingChanged = [this](bool editing){
        applicationAudio->arcEditing.store(editing, std::memory_order_relaxed);
        // A successful stroke or line calls notify() after it has added the
        // arc, and that callback marks the revision. Marking it merely
        // because the gesture ended would turn a refused stroke (the page is
        // full, or the line is too short) into an undo step.
    };
    // v1.33.4 (L15, part 2): the undo transaction. The editor says when a
    // change starts and when it is over; the app keeps the state from
    // before it (one snapshot per gesture - a drag is one undo step).
    score.onEditStart = [this](const juce::String& what){
        beginEdit (what);
        smoothGestureEdit = false;
    };
    score.onEditEnd   = [this]{
        endEdit();
        // v1.36: publish after the commit, not before it.
        // L2: a drag's release is still a continuous swap, not a structural
        // reset; the gesture's final snapshot fades in after a muted drag.
        publishModelSnapshot (smoothGestureEdit);
        smoothGestureEdit = false;
    };
    // R5.5: the gesture's third exit. A gesture that was cancelled (the
    // layer switched under it, a pinch took the pointer over) closes its
    // transaction without keeping it: there is no undo step, and the
    // document ends where it started. The snapshot goes out after the
    // cancel, because the gesture may have put the model back.
    score.onEditCancel = [this]{
        cancelEdit();
        publishModelSnapshot();
        smoothGestureEdit = false;
    };
    score.onUndo = [this]{ undo(); };
#if GUERRERO_INTEGRATION
    score.onRegenerateGuerrero = [this] (int arcId) { regenerateGuerreroArc (arcId); };
    score.onEditGuerreroRecipe = [this] (int arcId) { openGuerreroDialog (arcId); };
#endif
    score.onRedo = [this]{ redo(); };
    // WP8: the geometric transforms of the drawn curve. The app fills the
    // menu, so the File menu and the canvas show the same items, and it
    // runs the command.
    score.fillTransformMenu = [this](juce::PopupMenu& m, int firstId)
    {
        fillTransformMenu (m, firstId);
    };
    score.onTransformCommand = [this](int op){ transformArcs (op); };
    // WP9: the Convert As commands. The app fills the menu, so the File
    // menu and the canvas show the same items, and it runs the command.
    score.fillConvertMenu = [this](juce::PopupMenu& m, int firstId)
    {
        fillConvertMenu (m, firstId);
    };
    score.onConvertCommand = [this](int op){ convertAs (op); };
}

void MainComponent::buildEditors()
{
    // --- wave/env editors ---
    addAndMakeVisible(waveEd); addAndMakeVisible(envEd);
    // F2/F3 (2026-11-17): the bank manager rows own the editor selectors.
    waveLib.setSelector(waveEditBox);
    envLib.setSelector(envEditBox);
    addAndMakeVisible(waveLib); addAndMakeVisible(envLib);
    addAndMakeVisible(wSine); addAndMakeVisible(wSaw); addAndMakeVisible(wSqr); addAndMakeVisible(wTri);
    addAndMakeVisible(wNoise); addAndMakeVisible(wSmooth); addAndMakeVisible(wNorm);
    wSine.setName("wSine");
    eFlat.setName("envFlatBtn");
    // Miniature wave/envelope presets show both their icons and their
    // original text; tooltips describe the action in more detail.
    for (auto* b : { &wSine, &wSaw, &wSqr, &wTri, &wNoise, &wSmooth, &wNorm,
                     &eFlat, &ePerc, &eSwell, &eGate, &eStr })
        b->setTooltip ("Apply " + b->getButtonText() + " shape");
    // U11: the plates keep their short captions - the row is measured around
    // them, and a test pins each caption - so the whole word goes where a
    // screen reader looks instead: JUCE reads a button's accessible name from
    // Component::getTitle(), and nameEverything leaves a titled control alone.
    wSaw.setTitle   ("Sawtooth wave");
    wSqr.setTitle   ("Square wave");
    wTri.setTitle   ("Triangle wave");
    wSmooth.setTitle ("Smooth the wave three times");
    wNorm.setTitle  ("Normalise the wave to full level");
    ePerc.setTitle  ("Percussive envelope");
    addAndMakeVisible(eFlat); addAndMakeVisible(ePerc); addAndMakeVisible(eSwell); addAndMakeVisible(eGate); addAndMakeVisible(eStr);
    // WP9: the Convert As buttons (the wavetable as an envelope, the
    // envelope as a wavetable).
    addAndMakeVisible(waveAsEnvBtn); addAndMakeVisible(envAsWaveBtn);
    waveAsEnvBtn.setName ("waveAsEnvBtn");
    envAsWaveBtn.setName ("envAsWaveBtn");
    // P3: the convert buttons share the preset row with the shape presets,
    // so they name the dense row's role for themselves.
    upic::buttonIcons::declareRole (waveAsEnvBtn,
        upic::ui_metrics::control_roles::denseButton);
    upic::buttonIcons::declareRole (envAsWaveBtn,
        upic::ui_metrics::control_roles::denseButton);
    waveAsEnvBtn.setTooltip ("Make a new envelope from the wavetable (the wavetable stays)");
    envAsWaveBtn.setTooltip ("Make a new wavetable from the envelope (the envelope stays)");
    addAndMakeVisible(assignBtn); addAndMakeVisible(delArcBtn); addAndMakeVisible(muteArcBtn);
    // The three arc commands keep their names while their captions say
    // "selected" in full: JUCE names a button after its text, and the
    // look and feel's measurement, the tooltips and the tests read the name.
    assignBtn.setName ("assignBtn");
    delArcBtn.setName ("delArcBtn");
    muteArcBtn.setName ("muteArcBtn");
    // v1.34.4: the arc commands the canvas context menu had (Duplicate,
    // Select all) are buttons in the Voice section as well.
    addAndMakeVisible(dupArcBtn); addAndMakeVisible(selectAllBtn);
    dupArcBtn.setName ("dupArcBtn");
    selectAllBtn.setName ("selectAllBtn");
    dupArcBtn.setTooltip ("Duplicate the selected arc(s) (Ctrl+D)");
    selectAllBtn.setTooltip ("Select every arc on this page (Ctrl+A)");
    addAndMakeVisible(voiceLab); addAndMakeVisible(waveLab); addAndMakeVisible(envLab);
    toolLab.setVisible (false);

    // --- F4 (2026-11-17): the focus views -------------------------------
    // One button per panel: it maximises the panel (the permanent strip
    // stays, the other panels and the groups go) and the same button leaves
    // the focus again. The focus is a layout state - the panel sizes, the
    // scroll positions and the zoom levels are not touched by it.
    for (auto* b : { &scoreFocusBtn, &waveFocusBtn, &envFocusBtn })
    {
        addAndMakeVisible (b);
        b->setTooltip ("Maximise this panel (and restore it)");
    }
    scoreFocusBtn.setName ("scoreFocusBtn");
    waveFocusBtn.setName ("waveFocusBtn");
    envFocusBtn.setName ("envFocusBtn");
    scoreFocusBtn.onClick = [this]{
        setFocusedPanel (focusedPanel == FocusPanel::score ? FocusPanel::none
                                                           : FocusPanel::score);
    };
    waveFocusBtn.onClick = [this]{
        setFocusedPanel (focusedPanel == FocusPanel::wave ? FocusPanel::none
                                                          : FocusPanel::wave);
    };
    envFocusBtn.onClick = [this]{
        setFocusedPanel (focusedPanel == FocusPanel::env ? FocusPanel::none
                                                         : FocusPanel::env);
    };
    updateFocusButtons();

    auto curW = [this]() -> upic::Waveform* {
        for (auto& w : waveforms) if (w.id == document.selection().wave) return &w;
        return waveforms.empty() ? nullptr : &waveforms.front();
    };
    auto curE = [this]() -> upic::Envelope* {
        for (auto& e : envelopes) if (e.id == document.selection().envelope) return &e;
        return envelopes.empty() ? nullptr : &envelopes.front();
    };

    // v1.27: the bottom editor edits a wavetable shared by every arc that
    // names it. With a selection, beginEdit() forks a private copy first, so
    // the shape buttons (and drawing) cannot rewrite unrelated arcs.
    auto editWave = [this, curW](std::function<void(upic::Waveform&)> fn) {
        if (! waveEd.beginEdit()) return;
        {
            const juce::ScopedLock l(dataLock);
            if (auto* w = curW()) fn(*w);
        }
        waveEd.repaint();
        score.repaint();
        markModelChanged();
        publishModelSnapshot();
        waveEd.endEdit();
    };
    wSine.onClick = [editWave]{ editWave([](upic::Waveform& w){ w.makeSine(); }); };
    wSaw.onClick = [editWave]{ editWave([](upic::Waveform& w){ w.makeSaw(); w.smooth(1); }); };
    wSqr.onClick = [editWave]{ editWave([](upic::Waveform& w){ w.makeSquare(); w.smooth(2); }); };
    wTri.onClick = [editWave]{ editWave([](upic::Waveform& w){ w.makeTriangle(); }); };
    wNoise.onClick = [editWave]{ editWave([](upic::Waveform& w){
        // D16: noise is seeded and reproducible - the same click makes the
        // same table, and the seed is the one the tools card names.
        w.samples = upic::wave_shapes::shapeSamples (
            upic::wave_shapes::Shape::Noise, upic::kWaveSize,
            upic::wave_shapes::kDefaultSeed); }); };
    wSmooth.onClick = [editWave]{ editWave([](upic::Waveform& w){ w.smooth(3); }); };
    wNorm.onClick = [editWave]{ editWave([](upic::Waveform& w){ w.normalize(); }); };
    updateWaveButtonColours();

    // D16: the waveform editor's tools card. Every command runs through the
    // same wave transaction as the preset row, so each one is one undo step.
    waveEd.setOnOpenTools ([this]{ showWaveTools(); });
    waveToolsPopup.onShape = [editWave] (upic::wave_shapes::Shape shape, unsigned seed)
    {
        editWave ([shape, seed] (upic::Waveform& w)
        {
            w.samples = upic::wave_shapes::shapeSamples (shape, upic::kWaveSize, seed);
        });
    };
    waveToolsPopup.onWholeWave = [editWave] (upic::wave_shapes::WholeWave op)
    {
        editWave ([op] (upic::Waveform& w)
        {
            upic::wave_shapes::applyWholeWave (w.samples, op);
        });
    };
    waveToolsPopup.onBuildPartials = [editWave] (int count,
                                                  std::vector<float> amplitudes,
                                                  std::vector<float> phases)
    {
        editWave ([count, capturedAmplitudes = std::move (amplitudes),
                   capturedPhases = std::move (phases)] (upic::Waveform& w)
        {
            const auto partials = upic::wave_shapes::partialsFromLists (
                count, capturedAmplitudes, capturedPhases);
            w.samples = upic::wave_shapes::additiveCycleNormalized (
                partials, upic::kWaveSize);
        });
    };

    // v1.33.4 (M22): the envelope presets change the model, so they mark it
    // as changed - the status timer publishes the snapshot only then.
    // F3 (2026-11-17): a shared envelope forks before the preset changes it.
    auto editEnv = [this, curE](std::function<void(upic::Envelope&)> fn) {
        if (! envEd.beginEdit()) return;
        {
            const juce::ScopedLock l(dataLock);
            if (auto* e = curE()) fn(*e);
        }
        envEd.repaint();
        markModelChanged();
        publishModelSnapshot();
        envEd.endEdit();
    };
    eFlat.onClick = [editEnv]{ editEnv([](upic::Envelope& e){ e.presetFlat(); }); };
    ePerc.onClick = [editEnv]{ editEnv([](upic::Envelope& e){ e.presetPercussive(); }); };
    eSwell.onClick = [editEnv]{ editEnv([](upic::Envelope& e){ e.presetSwell(); }); };
    eGate.onClick = [editEnv]{ editEnv([](upic::Envelope& e){ e.presetGate(); }); };
    eStr.onClick = [editEnv]{ editEnv([](upic::Envelope& e){ e.presetStrings(); }); };

    // D17: the envelope editor's tools card. Every command runs through the
    // same envelope transaction as the preset row, so each one is one undo
    // step (and a shared envelope forks first, exactly as a preset does).
    envEd.setOnOpenTools ([this]{ showEnvTools(); });
    envToolsPopup.onGenerate = [editEnv] (upic::env_shapes::Generator g, float rate)
    {
        editEnv ([g, rate] (upic::Envelope& e)
        {
            e.points = upic::env_shapes::generate<upic::EnvPoint> (
                g, upic::env_shapes::kGeneratedPoints, rate);
        });
    };
    envToolsPopup.onFitDecay = [editEnv] (float rate)
    {
        editEnv ([rate] (upic::Envelope& e)
        {
            upic::env_shapes::fitDecay (e.points, rate);
        });
    };
    envToolsPopup.onSmooth = [editEnv]
    {
        editEnv ([] (upic::Envelope& e)
        {
            upic::env_shapes::smooth (e.points);
        });
    };
    envToolsPopup.onNormalize = [editEnv]
    {
        editEnv ([] (upic::Envelope& e)
        {
            upic::env_shapes::normalize (e.points);
        });
    };
    envToolsPopup.onMirrorTime = [editEnv]
    {
        editEnv ([] (upic::Envelope& e)
        {
            upic::env_shapes::mirrorTime (e.points);
        });
    };
    envToolsPopup.onMirrorAmp = [editEnv]
    {
        editEnv ([] (upic::Envelope& e)
        {
            upic::env_shapes::mirrorAmp (e.points);
        });
    };
    envToolsPopup.onScale = [editEnv] (float timeFactor, float ampFactor)
    {
        editEnv ([timeFactor, ampFactor] (upic::Envelope& e)
        {
            upic::env_shapes::scaleTime (e.points, timeFactor);
            upic::env_shapes::scaleAmp (e.points, ampFactor);
        });
    };

    // WP9: the Convert As commands. They make a NEW asset; the one being
    // edited stays what it was.
    waveAsEnvBtn.onClick = [this]{ convertAs (convertWaveAsEnvelope); };
    envAsWaveBtn.onClick = [this]{ convertAs (convertEnvAsWaveform); };

    assignBtn.onClick = [this]{
        {
            juce::ScopedLock l(dataLock);
            const auto ids = score.getSelectedArcs();
            for (auto& a : curPage().arcs)
            {
                if (std::find(ids.begin(), ids.end(), a.id) == ids.end()) continue;
                int w = waveBox.getSelectedId() - 1;
                int e = envBox.getSelectedId() - 1;
                if (w >= 0) a.waveformId = waveforms[(size_t)w].id;
                if (e >= 0) a.envelopeId = envelopes[(size_t)e].id;
                a.intensity = (float) intenSlider.getValue();
                a.mode = drawMatMode; // the current tab's material
                if (drawMatMode == 3) { int _ei = pmIndexEnvBox.getSelectedId(); a.pmIndexEnv = (_ei >= 2 && _ei - 2 < (int) envelopes.size()) ? envelopes[(size_t)(_ei - 2)].id : 0; }
                if (drawMatMode == 5) applyBankVoice (a); // U9g: an arc reassigned to the bank layer is born with the bank on show
                int si = upic::sample_material::slotIndexForItemId (sampleBox.getSelectedId());
                if (si >= 0 && si < (int) sampleSlots.size()) a.sampleId = sampleSlots[(size_t) si].id;
                a.refFreq = refSlider.getValue();
            }
        }
        score.repaint(); updateStatus(); refreshBoxes();
    };
    delArcBtn.onClick = [this]{
        score.deleteSelected(); // multi-selection aware
        updateStatus(); refreshBoxes();
    };
    muteArcBtn.onClick = [this]{
        juce::ScopedLock l(dataLock);
        const auto ids = score.getSelectedArcs();
        for (auto& a : curPage().arcs)
            if (std::find(ids.begin(), ids.end(), a.id) != ids.end()) a.muted = ! a.muted;
        score.repaint(); updateStatus();
    };
    // v1.34.4: the context menu's Duplicate and Select all are buttons now.
    dupArcBtn.onClick = [this]{
        score.duplicateSelected();
        updateStatus(); refreshBoxes(); refreshPointFields();
    };
    selectAllBtn.onClick = [this]{
        score.selectAll();
        syncControlsToArc (score.getSelectedArc());
        updateStatus(); refreshPointFields();
    };

    // F2/F3 (2026-11-17): one undo transaction per bank command. A refusal
    // returns false (the manager stays put; the model has flashed why), and
    // endEdit drops the empty snapshot.
    auto bankEdit = [this](const juce::String& label, const std::function<bool()>& fn) -> bool {
        beginEdit(label);
        const bool ok = fn();
        endEdit();
        return ok;
    };

    waveLib.onNew        = [this, bankEdit]{ return bankEdit("New wavetable",
                                        [this]{ return libraryNewWave(); }); };
    waveLib.onDuplicate  = [this, bankEdit]{ return bankEdit("Duplicate the wavetable",
                                        [this]{ return libraryDuplicateWave(); }); };
    waveLib.onRename     = [this, bankEdit](const juce::String& name){ return bankEdit("Rename the wavetable",
                                        [this, name]{ return libraryRenameWave(name); }); };
    waveLib.onDelete     = [this, bankEdit](int replacementId){ return bankEdit("Delete the wavetable",
                                        [this, replacementId]{ return libraryDeleteWave(replacementId); }); };
    waveLib.onMakeUnique = [this, bankEdit]{ return bankEdit("Make the wavetable unique",
                                        [this]{ return libraryMakeWaveUnique(); }); };

    envLib.onNew        = [this, bankEdit]{ return bankEdit("New envelope",
                                       [this]{ return libraryNewEnvelope(); }); };
    envLib.onDuplicate  = [this, bankEdit]{ return bankEdit("Duplicate the envelope",
                                       [this]{ return libraryDuplicateEnvelope(); }); };
    envLib.onRename     = [this, bankEdit](const juce::String& name){ return bankEdit("Rename the envelope",
                                       [this, name]{ return libraryRenameEnvelope(name); }); };
    envLib.onDelete     = [this, bankEdit](int replacementId){ return bankEdit("Delete the envelope",
                                       [this, replacementId]{ return libraryDeleteEnvelope(replacementId); }); };
    envLib.onMakeUnique = [this, bankEdit]{ return bankEdit("Make the envelope unique",
                                       [this]{ return libraryMakeEnvelopeUnique(); }); };

    // WP7 (Wave F, 2026-11-21): the user library. Publishing changes no
    // piece state, so it is not an undo transaction. Importing is one bank
    // command and therefore exactly one transaction. Reveal opens the folder.
    waveLib.onPublish = [this]{ return libraryPublishWave(); };
    waveLib.onImport  = [this, bankEdit]{ return bankEdit("Import the wavetable",
                                       [this]{ return libraryImportWave(); }); };
    waveLib.onReveal  = [this]{ return libraryRevealWave(); };
    envLib.onPublish  = [this]{ return libraryPublishEnvelope(); };
    envLib.onImport   = [this, bankEdit]{ return bankEdit("Import the envelope",
                                       [this]{ return libraryImportEnvelope(); }); };
    envLib.onReveal   = [this]{ return libraryRevealEnvelope(); };

    waveLib.onSourceChanged = [this] (LibraryManager::Source source)
    {
        if (source == LibraryManager::Source::User)
            refreshUserLibraryBoxes (upic::UserAssetKind::Wave);
        else
            refreshLibraryBoxes();
    };
    envLib.onSourceChanged = [this] (LibraryManager::Source source)
    {
        if (source == LibraryManager::Source::User)
            refreshUserLibraryBoxes (upic::UserAssetKind::Envelope);
        else
            refreshLibraryBoxes();
    };

    voiceLab.setText("VOICE (new + assign)", juce::dontSendNotification);
    voiceLab.setFont (upic::type_theme::font (upic::type_theme::look().smallBold));
    voiceLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().secondary));

}

// v1.33.3: the wavetable's shape buttons wear the colour of the wave they
// make - the same palette the arcs and the wave table use, so the button
// and the arcs it colours read as one thing. The two operations (Smooth,
// Norm) follow the wave that is being edited.
void MainComponent::updateWaveButtonColours()
{
    juce::TextButton* const shape[] = { &wSine, &wSaw, &wSqr, &wTri, &wNoise };
    for (int i = 0; i < 5; ++i)
    {
        const auto c = upic::paletteColour (i);
        shape[i]->setColour (juce::TextButton::buttonColourId,   c.withAlpha (0.55f));
        shape[i]->setColour (juce::TextButton::buttonOnColourId, c);
        shape[i]->setColour (juce::TextButton::textColourOffId,  juce::Colour(upic::text_theme::look().strong));
        shape[i]->setColour (juce::TextButton::textColourOnId,   juce::Colour(upic::text_theme::look().onAccent));
    }
    juce::Colour cur = upic::paletteColour (0);
    for (auto& w : waveforms)
        if (w.id == document.selection().wave) { cur = w.colour; break; }
    for (auto* b : { &wSmooth, &wNorm })
    {
        b->setColour (juce::TextButton::buttonColourId,   cur.withAlpha (0.40f));
        b->setColour (juce::TextButton::buttonOnColourId, cur.withAlpha (0.75f));
        b->setColour (juce::TextButton::textColourOffId,  juce::Colour(upic::text_theme::look().strong));
        b->setColour (juce::TextButton::textColourOnId,   juce::Colour(upic::text_theme::look().onAccent));
    }
}

MainComponent::~MainComponent()
{
    networkTimer.stopTimer();
    // Close the deferred lifecycle-callback gate before any member can be
    // destroyed. A callback queued by an off-thread release then observes
    // the closed gate and never dereferences this partially torn-down object.
    closeAudioPreviewCallbackGate();

    // R7.2 / host ASan: the audio selector observes the stand-alone host's
    // device manager. The host is a later member, so without this reset the
    // selector would outlive the manager and its destructor would remove a
    // change listener from freed memory.
    audioSelector.reset();

    // appLaf is a member, so it is destroyed before the Component base. Drop
    // the base class's weak reference first; otherwise the LookAndFeel
    // destructor sees a live owner and trips its debug assertion.
    setLookAndFeel (nullptr);

    // A plugin host can destroy the processor away from the message thread.
    // Stop the timer first, then wait for an already-running timer callback
    // to leave the message manager. No new callback can start after stopTimer.
    stopTimer();
    std::unique_ptr<juce::MessageManager::Lock> messageLock;
    if (auto* const messages = juce::MessageManager::getInstanceWithoutCreating();
        messages != nullptr && ! messages->isThisTheMessageThread())
        messageLock = std::make_unique<juce::MessageManager::Lock>();

    // F5: remember the fold levels and the view toggles (the app only; the
    // selftest never enables the file).
    saveSessionSettings();
    // UPIC-278: and the device choices (the app only, and before the device
    // is closed - the names are still there).
    saveDeviceChoice();
    osc.stop();
    // v1.33.4 (M28): the worker must be gone before the members it could
    // touch are. It is asked to stop first - a render checks the flag
    // between the blocks, so it ends at once.
    invalidatePitchTrace();
    jobs.shutdown();
    // v1.18: stop the audio thread first (no callback can be in flight), then
    // hand back the snapshots it owned so the handover can free them here.
    // R6.2: the publisher owns the handover now.
    // R7.2: the stand-alone audio host owns the device; it is closed here, so
    // no callback can be in flight while the snapshots are retired.
    if (standaloneAudioHost != nullptr)
        standaloneAudioHost->close();
    applicationAudio->snapshotPublisher.retireReader();
    applicationAudio->snapshotPublisher.clear();
#if GUERRERO_INTEGRATION
    applicationAudio->guerreroSchedulePublisher.retireReader (applicationAudio->guerreroScheduleLive);
    applicationAudio->guerreroSchedulePublisher.clear();
#if UPIC_LAB_WORKSPACE
    labPlaybackRequestedGeneration.store (0, std::memory_order_release);
    labPlaybackPublisher.retireReader (labPlaybackLive);
    labPlaybackPublisher.clear();
    labPlaybackPublished = false;
#endif
#endif
    applicationAudio->previewRouter.retireReader();
    applicationAudio->previewRouter.clear();
}

//==============================================================================
void MainComponent::paint(juce::Graphics& g)
{
    g.fillAll (upic::uiBackground());
    // one subtle card per toolbar row, so the transport / voice / material /
    // groove groups read as separate blocks (each with a faint tint)
    const auto& win = upic::window_theme::look();
    for (auto& card : toolbarGroups)
    {
        auto r = card.area;
        if (r.isEmpty()) continue;
        auto rf = r.toFloat().reduced (1.0f, 2.0f);
        g.setColour (juce::Colour (win.toolbarFill[(size_t) (card.colour & 3)]));
        g.fillRoundedRectangle (rf, 7.0f);
        g.setColour (juce::Colour (win.toolbarBorder[(size_t) (card.colour & 3)]));
        g.drawRoundedRectangle (rf, 7.0f, 1.0f);
    }
}

bool MainComponent::workbenchInSheetMode() const
{
#if GUERRERO_INTEGRATION
    return getWidth() > 0
           && getWidth() < upic::ui_metrics::surfaces::workbenchSidebarMinWidth
                               + upic::ui_metrics::surfaces::workbenchShellMinWidth;
#else
    return false;
#endif
}

int MainComponent::workbenchSidebarWidth() const
{
#if GUERRERO_INTEGRATION
    if (! guerreroWorkbench.isVisible()) return 0;
    const int w = getWidth();
    if (w <= 0) return 0;
    // W6 narrow policy: not enough room for the shell minimum plus the
    // sidebar minimum - the workbench becomes a full-window sheet.
    if (workbenchInSheetMode()) return 0;
    int side = workbenchSidebarWidthSetting > 0
                   ? workbenchSidebarWidthSetting
                   : (int) std::lround ((double) w * 0.36);
    side = juce::jlimit (upic::ui_metrics::surfaces::workbenchSidebarMinWidth,
                         upic::ui_metrics::surfaces::workbenchSidebarMaxWidth, side);
    const int leaveShell =
        juce::jmax (0, w - upic::ui_metrics::surfaces::workbenchShellMinWidth);
    side = juce::jmin (side, leaveShell);
    return juce::jmax (0, side);
#else
    return 0;
#endif
}

bool MainComponent::generatorInSheetMode() const
{
#if GUERRERO_INTEGRATION
    return getWidth() > 0
           && getWidth() < upic::ui_metrics::surfaces::generatorSidebarMinWidth
                               + upic::ui_metrics::surfaces::generatorShellMinWidth;
#else
    return false;
#endif
}

int MainComponent::generatorSidebarWidth() const
{
#if GUERRERO_INTEGRATION
    if (! generatorSidebar.isVisible()) return 0;
    const int w = getWidth();
    if (w <= 0) return 0;
    if (generatorInSheetMode()) return 0;
    int side = generatorSidebarWidthSetting > 0
                   ? generatorSidebarWidthSetting
                   : (int) std::lround ((double) w * 0.36);
    side = juce::jlimit (upic::ui_metrics::surfaces::generatorSidebarMinWidth,
                         upic::ui_metrics::surfaces::generatorSidebarMaxWidth,
                         side);
    const int leaveShell =
        juce::jmax (0, w - upic::ui_metrics::surfaces::generatorShellMinWidth);
    side = juce::jmin (side, leaveShell);
    return juce::jmax (0, side);
#else
    return 0;
#endif
}

juce::Rectangle<int> MainComponent::shellContentBounds() const
{
    auto r = getLocalBounds();
    // A docked right-hand sidebar reserves its column from the shell. The
    // workbench owns the right side while it is open; otherwise the
    // Performance generator sidebar does.
    const int wbSide = workbenchSidebarWidth();
    const int side = wbSide > 0 ? wbSide : generatorSidebarWidth();
    if (side > 0)
        r.removeFromRight (side + upic::ui_metrics::inlineGap);
    return r;
}

void MainComponent::resized()
{
    // F5: a previous fold pass hid some controls. Put them back before the
    // tab visibility rules below run again - they decide which controls the
    // current material actually shows, and the fold is applied on top.
    for (auto* c : foldHidden) if (c != nullptr) c->setVisible (true);
    foldHidden.clear();

    // P1: restore the full labels before the layout can shorten an Exit to
    // its icon-only fallback.
    updateFocusButtons();

    // The Panels face follows the panels it puts away, so any layout pass
    // (an open surface, a closed editor, a session load) keeps it honest.
    syncPanelsToggle();

    // All sizes below are *design units* (dp). On high-density displays the
    // whole component tree is placed in dp space (Main.cpp sets the JUCE
    // global scale factor to the display density), so controls keep a
    // constant physical size. Narrow windows wrap toolbar rows; if the
    // height budget still doesn't fit, the grid shrinks (down to 55%) —
    // tablets stay at 1x, small screens degrade gracefully.
    struct FlowItem
    {
        juce::Component* label = nullptr; int labelW = 0;
        juce::Component* comp  = nullptr; int w = 0;
        bool flex = false;       // takes the rest of the line (the status)
        int minSlice = 0;
        // F11: a knob's width depends on the narrow layout's fallback (the
        // horizontal slider needs more room than the rotary one).
        bool knob = false;
        // v1.34.3: the caption sits beside the control on the control row
        // (not above it) - the compact "Wave: [box]" in the Voice card.
        bool inlineLabel = false;
        // v1.34.3: this cell starts a new line in its card (the Pitch
        // buttons stay above the frequency-space dropdown).
        bool newLine = false;
        // v1.34.3: sit at the top of the line instead of its bottom (the
        // Pitch dropdown under the buttons would otherwise drop to the
        // knob's baseline, leaving a tall gap above it).
        bool topAlign = false;
        // v1.34.4: this knob spans the card's rows - it takes the right
        // column and its disc is cut in half by the row boundary.
        bool spansRows = false;
    };
    struct FlowGroup
    {
        juce::String name;
        std::vector<FlowItem> items;
        // v1.34: the card's title row - the group's disclosure toggle.
        juce::ToggleButton* header = nullptr;
    };

    // --- the width a control needs for its WHOLE text ---
    // v1.33.3: JUCE draws a button's text fitted into two lines, so a
    // narrow button wrapped its label, and a dropdown cut its text off.
    // Every control is measured here (in design units) and the flow gives
    // it at least that width, so the text is always whole.
    //
    // P3: the measurement is the role's own formula, and the look and feel
    // owns it (it knows the fonts and the furniture). The result is on the
    // 4 dp grid, so two controls of the same role differ by a whole step.
    appLaf.uiScale = 1.0f;   // the measurement is in design units
    auto neededWidth = [&] (juce::Component* c) -> int
    {
        if (c == nullptr) return 0;
        juce::Font f (juce::FontOptions{});
        juce::String text;
        if (auto* t = dynamic_cast<juce::ToggleButton*> (c))
        { text = t->getButtonText(); f = appLaf.toggleFont (c); }
        else if (auto* b = dynamic_cast<juce::TextButton*> (c))
        { text = b->getButtonText(); f = appLaf.buttonFont (c); }
        else if (auto* cb = dynamic_cast<juce::ComboBox*> (c))
        { text = cb->getText(); f = appLaf.buttonFont (c); }
        else if (auto* l = dynamic_cast<juce::Label*> (c))
        {
            // a label is not a control role: it has no furniture and it is
            // never ellipsized, so it keeps its own 6 dp of room.
            text = l->getText();
            f = appLaf.getLabelFont (*l);
            if (text.isEmpty()) return 0;
            return juce::GlyphArrangement::getStringWidthInt (f, text) + 6;
        }
        else return 0;
        if (text.isEmpty()) return 0;
        return appLaf.widthFor (c, text, f);
    };

    // --- P3: the tab strip's measured cells ---------------------------------
    // The strip's cells are measured with the same role formulas, in design
    // units (the strip's scale multiplies them when it is placed). The
    // engine hides the cells that do not fit - it never clips a caption.
    upic::layout::TabStripWidths tabWidths;
    {
        // P6: each cell is measured with the step its own row wears.
        tabWidths.osc     = appLaf.widthFor (&matOscTog,    matOscTog.getButtonText(),    appLaf.buttonFont (&matOscTog));
        tabWidths.sample  = appLaf.widthFor (&matSampleTog, matSampleTog.getButtonText(), appLaf.buttonFont (&matSampleTog));
        tabWidths.live    = appLaf.widthFor (&matLiveTog,   matLiveTog.getButtonText(),   appLaf.buttonFont (&matLiveTog));
        tabWidths.pm      = appLaf.widthFor (&matPmTog,     matPmTog.getButtonText(),     appLaf.buttonFont (&matPmTog));
        // U9h: the fifth cell is measured like the others, not guessed - the
        // engine hides a cell that does not fit rather than clipping a caption.
        tabWidths.bank    = appLaf.widthFor (&matBankTog,   matBankTog.getButtonText(),   appLaf.buttonFont (&matBankTog));
        tabWidths.hints   = appLaf.widthFor (&hintsTog,     hintsTog.getButtonText(),     appLaf.buttonFont (&hintsTog));
        tabWidths.env     = appLaf.widthFor (&envTog,       envTog.getButtonText(),       appLaf.buttonFont (&envTog));
        tabWidths.wave    = appLaf.widthFor (&waveTog,      waveTog.getButtonText(),      appLaf.buttonFont (&waveTog));
        tabWidths.workspace = appLaf.widthFor (&workspaceBtn, workspaceBtn.getButtonText(), appLaf.buttonFont (&workspaceBtn));
        tabWidths.arcList = appLaf.widthFor (&arcListBtn,   arcListBtn.getButtonText(),   appLaf.buttonFont (&arcListBtn));
        tabWidths.close   = appLaf.widthFor (&scoreFocusBtn, scoreFocusBtn.getButtonText(), appLaf.buttonFont (&scoreFocusBtn));
        tabWidths.closeIcon = upic::ui_metrics::width_roles::iconOnlyButton;
    }

    // the number of lines of a hint text (the hints are one item per line)
    auto lineCount = [] (const juce::String& t) -> int
    {
        int n = 1;
        for (int i = 0; i < t.length(); ++i)
            if (t[i] == static_cast<juce_wchar> ('\n')) ++n;
        return n;
    };

    auto fitItem = [&] (juce::Component* l, int lw, juce::Component* c, int w) -> FlowItem
    {
        FlowItem it;
        it.label = l;
        it.labelW = (l != nullptr) ? juce::jmax (lw, neededWidth (l)) : 0;
        it.comp = c;
        it.w = (c != nullptr) ? juce::jmax (w, neededWidth (c)) : 0;
        return it;
    };
    auto F  = [&] (juce::Component* c, int w) { return fitItem (nullptr, 0, c, w); };
    auto FL = [&] (juce::Component* l, int lw, juce::Component* c, int w)
              { return fitItem (l, lw, c, w); };
    // v1.34.3: a label on the control row, to the left of its control.
    auto FI = [&] (juce::Component* l, int lw, juce::Component* c, int w)
    {
        auto it = fitItem (l, lw, c, w);
        it.inlineLabel = true;
        return it;
    };
    auto FX = [&] (juce::Component* c, int minSlice)
    { FlowItem it; it.comp = c; it.flex = true; it.minSlice = minSlice; return it; };
    // F11: a knob is a vertical card cell now - the caption above, the
    // large disc, the value below. The cell's default width is the knob's.
    auto FK = [&] (juce::Component* l, int lw, upic::Knob* c)
    {
        auto it = fitItem (l, lw, c, upic::Knob::kCellWidth);
        it.knob = true;
        return it;
    };

    // R5.7: a cell of a panel description becomes a flow item. The edge
    // (Source/SievePanel.h, Source/FrequencyInspector.h) says how the cell
    // is drawn - the control alone, the caption above it, the caption beside
    // it on its row, or a knob (whose caption sits above the disc). The app
    // binds the roles to its widgets, so the card below is the edge's
    // description and the two cannot disagree.
    auto addCell = [&] (FlowGroup& group, const ControlBinding& binding,
                        upic::inspector::Kind kind,
                        int labelWidth, int width, bool startsNewLine)
    {
        if (kind == upic::inspector::Kind::Knob)
        {
            // a knob cell needs a knob: if the app bound something else,
            // the cell is skipped (the suite pins the two against each
            // other)
            if (auto* knob = dynamic_cast<upic::Knob*> (binding.control))
            {
                auto it = FK (binding.label, labelWidth, knob);
                it.newLine = startsNewLine;
                group.items.push_back (it);
            }
            return;
        }

        FlowItem it;
        if (kind == upic::inspector::Kind::Labelled)
            it = FL (binding.label, labelWidth, binding.control, width);
        else if (kind == upic::inspector::Kind::Inline)
            it = FI (binding.label, labelWidth, binding.control, width);
        else
            it = F (binding.control, width);
        it.newLine = startsNewLine;
        group.items.push_back (it);
    };

    // v1.21: the material row shows the CURRENT tab's material - the tab IS
    // the material (v1.8). The other tab's controls are hidden, not left in
    // place, so the row does not get crowded and the two pitch selectors
    // (the Sample one and the Live one) cannot be confused.
    //
    // R5.6: the material inspector's own edge says what the current material
    // shows (Source/MaterialInspector.h). The app binds the roles to its
    // widgets, so this pass is one walk over the inspector's controls - and
    // the card below is built from the same description, so the two can no
    // longer disagree.
    const auto& material = upic::material_inspector::describe (drawMatMode);
    for (auto control : upic::material_inspector::allControls())
    {
        const auto& binding = materialControls[(size_t) control];
        const bool shown = material.shows (control);
        if (binding.label != nullptr) binding.label->setVisible (shown);
        if (binding.control != nullptr) binding.control->setVisible (shown);
    }
    // The wavetable selector only applies to Osc and PM arcs. Sample arcs
    // play the slot and Live arcs transpose the mic input, so showing a
    // carrier wave there was misleading - and left a dead gap in the row.
    const bool showWaveCtl = material.shows (upic::material_inspector::Control::Wave);

    // --- the toolbar's groups ---
    // v1.33.3: the groups keep their internal grouping and wrap onto the
    // next line when there is no room. v1.34.2: the card order is set by
    // the rank table at the end (the user's order).
    std::vector<FlowGroup> groups;

    // transport: Play and Stop live in the permanent strip (F5), so they stay
    // reachable at every fold level.
    groups.push_back ({ "transport", { F(&loopBtn, 64),
                                        F(&seqBtn, 60), F(&revPlayBtn, 64), F(&pressBtn, 96),
                                        F(&scrubBtn, 72), F(&perfBtn, 60) } });

    // the pages and the drawing tools (M37: the File card is gone; Settings
    // and Clear moved to the main button row and the Tool dropdown became
    // this card's direct buttons)
    // v1.34.2: the page selector's caption went; the group header already
    // says "Pages", so the box is the card's first cell.
    groups.push_back ({ "pages", { F(&pageBox, 150),
                                   F(&pageAddBtn, 30), F(&pageDupBtn, 46), F(&pageDelBtn, 30) } });
    {
        FlowGroup drawing { "drawing", {} };
        static const int toolWidths[12] = { 58, 54, 54, 74, 60, 54, 70, 58, 72, 62, 68, 62 };
        for (int i = 0; i < 12; ++i)
            drawing.items.push_back (F (&drawToolBtns[(size_t) i], toolWidths[i]));
        groups.push_back (drawing);
    }

    // the tempo and the clock
    groups.push_back ({ "tempo", { FK(&tempoLab, 40, &tempoSlider) } });
    // v1.34.3: acceleration gets a card of its own (the Page card keeps
    // only its ambitus and its four frequency spaces).
    //
    // R5.7: the card is the frequency inspector's description - the edge
    // says which cell the acceleration is and how it is drawn.
    {
        FlowGroup accel { "accel", {} };
        const auto& freq = upic::frequency_inspector::describe();
        for (auto& cell : freq.accel)
            addCell (accel, frequencyControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (accel);
    }
    groups.push_back ({ "clock", { F(&timeLab, 150) } });

    // the voice: what is drawn (the carrier wave, the envelope). The tool
    // selector lives in the permanent strip (F5).
    {
        FlowGroup voice { "voice", {} };
        if (showWaveCtl)
            voice.items.push_back (FI (&waveLab, 42, &waveBox, 140));
        voice.items.push_back (FI (&envLab, 34, &envBox, 140));
        groups.push_back (voice);
    }
    // ... and how it sounds: the intensity, the duration and the master
    // gain are one theme, so they stay together in their own group.
    groups.push_back ({ "levels", { FK (&intenLab, 40, &intenSlider),
                                    FL (&dynLab, 30, &dynBox, 74),
                                    FK (&durLab, 30, &durSlider),
                                    FK (&masterLab, 52, &masterSlider) } });
    // the pitch: the snap, the discrete step (the arc's pitch moves
    // through a temperament) and the arc's frequency space (the UPIC's
    // four tables). The step belongs to the arc's voice, not to one
    // material, so it shows in every tab. v1.34.4: the card is two
    // columns - the buttons over the frequency-space dropdown on the
    // left, the division knob spanning both rows on the right.
    {
        FlowGroup pitch { "pitch", {} };
        pitch.items.push_back (F (&snapBtn, 68));
        pitch.items.push_back (F (&stepBtn, 76));
        auto stepDiv = FK (&stepDivLab, 52, &stepDivSlider);
        stepDiv.spansRows = true;
        pitch.items.push_back (stepDiv);
        // R5.7: the arc's own frequency space is the frequency inspector's
        // cell - the edge says it is a labelled cell on its own row.
        const auto& freq = upic::frequency_inspector::describe();
        for (auto& cell : freq.pitch)
            addCell (pitch, frequencyControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (pitch);
    }

    // U9: the page's two grains. They are page settings, but they are dials,
    // and the toolbar keeps its dials in one row of cards - so they get a card
    // of their own in that row rather than two knobs inside the page's card of
    // dropdowns, where a knob cell would sit on the row above the controls.
    //
    // R5.7: the card is the frequency inspector's description.
    {
        FlowGroup grains { "grains", {} };
        const auto& freq = upic::frequency_inspector::describe();
        for (auto& cell : freq.grains)
            addCell (grains, frequencyControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (grains);
    }

    // the material: the current tab's own controls
    //
    // R5.6: the card is the edge's description - the same list the
    // visibility pass above walks, so a control cannot be shown without a
    // cell or left in the card without being shown.
    {
        FlowGroup mat { "material", {} };
        for (auto& cell : material.card)
        {
            addCell (mat, materialControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
            // v1.36: the card's right column (the Sample card's four knobs)
            // spans the rows beside it - the Pitch card's layout.
            if (cell.spansRows && cell.kind == upic::inspector::Kind::Knob
                && ! mat.items.empty())
                mat.items.back().spansRows = true;
        }
        groups.push_back (mat);
    }

    // v1.33: the sieve is its own section. It quantises the pitch; it
    // is not a tool and it is not a page setting.
    //
    // R5.7: the card is the sieve panel's description - the edge says which
    // cells the sieve holds and how they are drawn.
    {
        FlowGroup sieve { "sieve", {} };
        const auto& panel = upic::sieve_panel::describe();
        for (auto& cell : panel.card)
            addCell (sieve, sieveControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (sieve);
    }

    // v1.33: the GLOBAL magnets - the stick and the time grid. Every
    // page and every sieve zone follows these two (a zone can set its
    // own m/R and its own time grid, but not its own stick).
    //
    // R5.7: the card is the sieve panel's description too - the magnets
    // are the sieve's neighbours.
    {
        FlowGroup magnets { "magnets", {} };
        const auto& panel = upic::sieve_panel::describe();
        for (auto& cell : panel.magnets)
            addCell (magnets, sieveControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (magnets);
    }

    // v1.33: the page's frequency settings - its ambitus and its four
    // frequency spaces (the UPIC's tables). v1.34.3: the acceleration
    // moved to its own card.
    //
    // R5.7: the card is the frequency inspector's description.
    {
        FlowGroup page { "page", {} };
        const auto& freq = upic::frequency_inspector::describe();
        for (auto& cell : freq.page)
            addCell (page, frequencyControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (page);
    }

    // WP2/WP3/WP5: the amplitude table, the groups and the modulator.
    groups.push_back ({ "amp", { FI(&ampTableLab, 34, &ampTableBox, 150),
                                  F(&ampTableBtn, 76),
                                  F(&groupBtn, 86) } });

    // R5.9: the card is the modulation controls' description - the edge says
    // which cells the card holds and how they are drawn.
    {
        FlowGroup mod { "mod", {} };
        const auto& modulation = upic::modulation_controls::describe();
        for (auto& cell : modulation.card)
            addCell (mod, modulationControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (mod);
    }

    // --- WP6.4: the mixer (WP7 adds its own card in its marked block) ---
    //
    // R5.9: the card is the channel controls' description - the edge says
    // which cells the card holds and how they are drawn.
    {
        FlowGroup ch { "ch", {} };
        const auto& mixer = upic::channel_controls::describe();
        for (auto& cell : mixer.card)
            addCell (ch, channelControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (ch);
    }
    // --- end WP6.4 ---

    // WP4: the performance sequences.
    //
    // R5.8: the card is the sequence transport's description
    // (Source/SequenceTransport.h) - the edge says which cells the card
    // holds and how they are drawn, so the card and the edge cannot
    // disagree.
    {
        FlowGroup seq { "seq", {} };
        const auto& transport = upic::sequence_transport::describe();
        for (auto& cell : transport.card)
            addCell (seq, sequenceControls[(size_t) cell.control],
                     cell.kind, cell.labelWidth, cell.width, cell.newLine);
        groups.push_back (seq);
    }

    // v1.34.3: the tools card is the Generator; its caption is the title,
    // so the "Gen" label above the dropdown is gone.
    // D2: the Shape tool's options opener joins the same card. The card
    // wraps inside itself, so the permanent strip does not grow.
    // D7: the Snap to geometry quick toggle joins the same card; its width
    // is its measured toggle role so the caption stays whole.
    groups.push_back ({ "tools", { F(&genBox, 220), F(&toolOptionsBtn, 96),
                                   F(&snapToGeoBtn, 0), F(&intensityDisplayBtn, 0),
                                   F(&liveAuditionBtn, 0), F(&pieceBandBtn, 0),
                                   F(&pieceVoiceBtn, 0) } });

    // the scrub's parameters and the arc dragging
    groups.push_back ({ "scrub", { FK(&scrubLenLab, 60, &scrubLenSlider),
                                   FK(&scrubCrossLab, 70, &scrubCrossSlider),
                                   FK(&scrubTailLab, 60, &scrubTailSlider),
                                   FK(&scrubGrainLab, 70, &scrubGrainSlider) } });
    groups.push_back ({ "drag", { F(&muteDragBtn, 90),
                                  FK(&dragSmoothLab, 70, &dragSmoothSlider) } });

    // the status line: its card is measured to the one-line text
    groups.push_back ({ "status", { FX (&statusLab, kStatusMinWidthDp) } });

    // v1.35: the user's four toolbar bands. A band starts on a new row at
    // the layout's left edge, so its first card is always snapped to the
    // left; the cards inside a band keep the order below and wrap onto the
    // band's next row when the window is narrow. File joins the first band
    // before Transport (the user's choice), so it sits right under the
    // permanent strip's File button.
    //
    // Every card needs a place: a card without one sorts AFTER the bands
    // (the rank of an unknown name is the table's length).
    static const char* const band0[] = {
        "transport", "seq", "pages", "drawing", "voice"
    };
    static const char* const band1[] = {
        "amp", "mod", "ch", "sieve", "tools"
    };
    static const char* const band2[] = {
        "tempo", "accel", "levels", "material", "magnets",
        "scrub", "drag", "pitch", "grains"
    };
    static const char* const band3[] = {
        "page", "clock", "status"
    };
    struct Band
    {
        const char* const* cards;
        int count;
    };
    static const Band bands[] = {
        { band0, (int) juce::numElementsInArray (band0) },
        { band1, (int) juce::numElementsInArray (band1) },
        { band2, (int) juce::numElementsInArray (band2) },
        { band3, (int) juce::numElementsInArray (band3) }
    };
    auto cardBand = [] (const juce::String& name) -> int
    {
        for (int b = 0; b < (int) juce::numElementsInArray (bands); ++b)
            for (int i = 0; i < bands[b].count; ++i)
                if (name == bands[b].cards[i])
                    return b;
        return (int) juce::numElementsInArray (bands);
    };
    auto cardRank = [] (const juce::String& name) -> int
    {
        int rank = 0;
        for (int b = 0; b < (int) juce::numElementsInArray (bands); ++b)
            for (int i = 0; i < bands[b].count; ++i, ++rank)
                if (name == bands[b].cards[i])
                    return rank;
        return rank;
    };
    std::stable_sort (groups.begin(), groups.end(),
                      [&] (const FlowGroup& a, const FlowGroup& b)
                      { return cardRank (a.name) < cardRank (b.name); });

    // the Hints view toggle owns the sidebar (below): the two explanation
    // labels are no longer part of the flow.
    if (pluginMode_) // host audio: no device selector button in the flow
        for (auto& grp : groups)
            grp.items.erase (std::remove_if (grp.items.begin(), grp.items.end(),
                                             [this] (const FlowItem& it){ return it.comp == &audioBtn; }),
                             grp.items.end());

    // F5 (2026-11-17): the permanent strip. These controls stay reachable
    // whatever the groups do: the menu, the transport, the active tool and
    // - outside a focus view - the Restore button. It is a flow group of its
    // own, so it wraps inside itself on a narrow window instead of pushing
    // controls out.
    //
    // P1: a focus view hides Restore with the groups; it has no visible
    // effect there and its 84 dp cell is better spent on the focused panel.
    const bool anyFocus = focusedPanel != FocusPanel::none;
    std::vector<FlowItem> stripItems { F(&menuBtn, 74),
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
                                       F(&workspacePerfBtn, 108),
                                       F(&workspaceLabBtn, 72),
#endif
                                       F(&playBtn, 90),
                                       F(&stopBtn, 70),
                                       F(&undoBtn, 70),
                                       F(&redoBtn, 70),
                                       F(&cutBtn, 72),
                                       F(&copyBtn, 72),
                                       F(&pasteBtn, 76),
                                       F(&settingsBtn, 78),
                                       F(&clearBtn, 64) };
    if (! anyFocus)
        stripItems.push_back (F(&restoreGroupsBtn, 84));
    // The collapse controls: Panels, Collapse, Layers and Close all. They
    // stay in every view - including a focus view - because the way back
    // from a collapse must never be one of the things a collapse hides.
    stripItems.push_back (F(&closePanelsBtn, 72));
    stripItems.push_back (F(&collapseToolsBtn, 84));
    stripItems.push_back (F(&hideLayersBtn, 72));
    stripItems.push_back (F(&closeAllToolsBtn, 88));
    std::vector<FlowGroup> stripGroups;
    stripGroups.push_back ({ "permanent", std::move (stripItems) });
    restoreGroupsBtn.setVisible (! anyFocus);

    // F5: apply the session's fold level to every group. The disclosure
    // toggle (captioned with the group's name) is the group's first item,
    // so it is always visible - a collapsed group can be brought back
    // without the Restore button. A collapsed group's controls and its card
    // go, and the controls are hidden so they cannot float over the bare
    // canvas.
    //
    // F4/P1: a focus view hides every group, including its disclosure
    // toggle and card - the permanent strip is what stays. The session's own
    // fold levels are not touched, so leaving the focus brings the groups
    // back exactly as they were.
    for (auto& t : groupToggles)
        t.second->setVisible (false);
    std::vector<FlowGroup> shownGroups;
    for (auto& grp : groups)
    {
        if (anyFocus)
        {
            for (auto& it : grp.items)
            {
                if (it.comp != nullptr)
                {
                    it.comp->setVisible (false);
                    foldHidden.push_back (it.comp);
                }
                if (it.label != nullptr)
                {
                    it.label->setVisible (false);
                    foldHidden.push_back (it.label);
                }
            }
            continue;
        }

        // Collapse folds every toolbar card to its header (File, Transport,
        // Sequences, ...) without touching the user's own fold levels; a
        // second press brings the cards back exactly as they were.
        const auto level = toolsCollapsed
            ? (collapsedExpandedGroups.count (grp.name) > 0 ? GroupLevel::expanded
                                                            : GroupLevel::collapsed)
            : groupLevelFor (grp.name);

        auto* fold = ensureGroupToggle (grp.name);
        fold->setVisible (true);
        fold->setToggleState (level == GroupLevel::expanded, juce::dontSendNotification);

        // v1.34: the disclosure is the card's header, not an item in the
        // card's flow.
        FlowGroup shown { grp.name, {}, fold };

        if (level == GroupLevel::expanded)
        {
            for (auto& it : grp.items)
                shown.items.push_back (it);
        }
        else
        {
            for (auto& it : grp.items)
            {
                if (it.comp != nullptr)
                {
                    it.comp->setVisible (false);
                    foldHidden.push_back (it.comp);
                }
                if (it.label != nullptr)
                {
                    it.label->setVisible (false);
                    foldHidden.push_back (it.label);
                }
            }
        }
        shownGroups.push_back (std::move (shown));
    }

    auto b = shellContentBounds().reduced (upic::ui_metrics::shellMargin);
    const int rowH36 = upic::ui_metrics::permanentStrip;
    const int minScoreH = upic::ui_metrics::responsive::scoreMinHeight;
    const int minEdH = upic::ui_metrics::responsive::editorMinHeight;
    // v1.7 view state: the editors can be hidden individually; with both
    // hidden the voice controls fall back to a slim strip so the canvas
    // takes over the whole bottom area.
    const bool anyEditors = waveEditorShown() || envelopeEditorShown();

    // --- the card layout engine's adapter ----------------------------------
    // CardLayoutEngine owns the geometry (the card flow, the cell packing,
    // the spans, the rounding). This component owns the widgets: it measures
    // the text in design units, hands the engine a plain specification, and
    // applies the result with setBounds(). The engine never sees a
    // juce::Component.
    auto layoutMetrics = []()
    {
        upic::layout::LayoutMetrics m;
        m.knobCellWidth    = upic::Knob::kCellWidth;
        m.knobCellHeight   = upic::Knob::kCellHeight;
        m.knobCellCaptionH = upic::Knob::kCellCaptionH;
        m.knobCellPillH    = upic::Knob::kCellPillH;
        m.knobCellGap      = upic::Knob::kCellGap;
        return m;
    };

    // v1.34.3: a knob's caption sits above its disc; the cell is at least as
    // wide as the caption needs.
    auto captionWidthDp = [] (juce::Component* l) -> int
    {
        if (auto* lab = dynamic_cast<juce::Label*> (l))
        {
            juce::Font f (upic::type_theme::font (upic::type_theme::look().knobCaption));
            return juce::GlyphArrangement::getStringWidthInt (f, lab->getText()) + 8;
        }
        return 0;
    };
    auto headerWidthDp = [&] (const FlowGroup& grp) -> int
    {
        if (grp.header == nullptr)
            return 0;
        juce::Font f (upic::type_theme::font (upic::type_theme::look().interactive));
        // P3: the header is the group-header role - a toggle with a larger
        // minimum and a larger trailing room.
        return appLaf.headerWidthFor (grp.header, grp.header->getButtonText(), f);
    };

    auto toSpec = [&] (const FlowGroup& grp) -> upic::layout::CardSpecification
    {
        upic::layout::CardSpecification card;
        card.hasHeader = grp.header != nullptr;
        card.headerWidthDp = headerWidthDp (grp);
        card.band = cardBand (grp.name);
        card.items.reserve (grp.items.size());
        for (auto& it : grp.items)
        {
            upic::layout::CellSpecification c;
            c.hasLabel = it.label != nullptr;
            c.hasComp = it.comp != nullptr;
            c.labelWidthDp = it.labelW;
            c.widthDp = it.w;
            c.minSliceDp = it.minSlice;
            c.flex = it.flex;
            c.knob = it.knob;
            c.inlineLabel = it.inlineLabel;
            c.newLine = it.newLine;
            c.topAlign = it.topAlign;
            c.spansRows = it.spansRows;
            if (it.flex) c.statusTextWidthDp = neededWidth (it.comp);
            if (it.knob) c.captionWidthDp = captionWidthDp (it.label);
            card.items.push_back (c);
        }
        return card;
    };

    auto applyCard = [&] (const FlowGroup& grp,
                          const upic::layout::CardPlacement& placed, float sc)
    {
        if (grp.header != nullptr && placed.hasHeader)
            grp.header->setBounds (toJuceRect (placed.header));

        for (const auto& cp : placed.cells)
        {
            if (cp.item < 0 || cp.item >= (int) grp.items.size()) continue;
            auto& it = grp.items[(size_t) cp.item];

            // a knob takes its caption from the label and draws it itself
            if (it.knob && it.comp != nullptr)
            {
                juce::String caption;
                if (auto* lab = dynamic_cast<juce::Label*> (it.label))
                    caption = lab->getText();
                if (auto* knob = dynamic_cast<upic::Knob*> (it.comp))
                {
                    knob->setDesignScale (sc);
                    knob->setCellCaption (caption);
                    knob->setFallback (upic::Knob::shouldFallBack (sc));
                }
            }

            if (cp.hasLabel && ! cp.hideLabel && ! cp.ownsBody && it.label != nullptr)
                it.label->setBounds (toJuceRect (cp.label));
            if (cp.hasComp && it.comp != nullptr)
                it.comp->setBounds (toJuceRect (cp.comp));
            if (cp.hideLabel && it.label != nullptr)
                it.label->setVisible (false);
        }
    };

    auto applyStrip = [&] (const FlowGroup& grp,
                           const upic::layout::StripCardPlacement& placed)
    {
        for (const auto& cp : placed.cells)
        {
            if (cp.item < 0 || cp.item >= (int) grp.items.size()) continue;
            auto& it = grp.items[(size_t) cp.item];
            if (cp.hasLabel && it.label != nullptr)
                it.label->setBounds (toJuceRect (cp.label));
            if (cp.hasComp && it.comp != nullptr)
                it.comp->setBounds (toJuceRect (cp.comp));
        }
    };

    auto specsOf = [&] (const std::vector<FlowGroup>& list)
    {
        std::vector<upic::layout::CardSpecification> specs;
        specs.reserve (list.size());
        for (auto& grp : list) specs.push_back (toSpec (grp));
        return specs;
    };

    // --- the permanent strip's flow ---------------------------------------
    // The strip stays a compact row of controls above the cards (it is the
    // menu + transport + tool + Restore, not a tool group).
    auto flowStrip = [&] (const std::vector<FlowGroup>& list, juce::Rectangle<int> area,
                          float sc, bool place, std::vector<ToolbarCard>* rects,
                          int& groupColour) -> int
    {
        upic::layout::CardLayoutConstraints c;
        c.area = toEngineRect (area);
        c.scale = sc;
        c.metrics = layoutMetrics();

        const auto result = upic::layout::layoutStrip (specsOf (list), c);
        for (const auto& placed : result.cards)
        {
            const auto& grp = list[(size_t) placed.card];
            if (rects != nullptr)
                for (const auto& seg : placed.segments)
                    rects->push_back ({ toJuceRect (seg.bounds), groupColour, grp.name });
            if (place)
                applyStrip (grp, placed);
            ++groupColour;
        }
        return result.rows;
    };

    // --- the cards ---------------------------------------------------------
    // v1.34 (2026-11-18): every group is a card, like the EQ reference. The
    // card's header is the group's disclosure toggle; its cells are the
    // group's controls. A knob's cell is vertical (caption above, large
    // disc, value below); a labelled control keeps its label as the
    // caption; a bare control sits on the card's control row. The cards
    // wrap into rows - there is no scrolling - and a card that is wider
    // than the window wraps its own cells inside itself.
    auto layoutCards = [&] (const std::vector<FlowGroup>& list, juce::Rectangle<int> area,
                            float sc, bool place, std::vector<ToolbarCard>* rects,
                            int& groupColour, int* rowsOut = nullptr,
                            std::vector<upic::layout::BandOverflowPlacement>* bandOut = nullptr,
                            std::vector<int>* hiddenOut = nullptr) -> int
    {
        upic::layout::CardLayoutConstraints c;
        c.area = toEngineRect (area);
        c.scale = sc;
        c.metrics = layoutMetrics();
        // Snap mode: no card is shrunk; each band's hidden cards are listed
        // by that band's own 3-dot (bandOut).
        c.snap = snapUi;
        c.overflowWidth = (int) std::lround (36.0f * sc);
        c.pinnedBands.clear();
        if (snapUi)
            for (int bandIndex = 0; bandIndex < 4; ++bandIndex)
                if (bandPins[(size_t) bandIndex].isNotEmpty())
                    c.pinnedBands.push_back (bandIndex);

        const auto result = upic::layout::layoutCards (specsOf (list), c);
        if (rowsOut != nullptr) *rowsOut = result.rows;
        if (bandOut != nullptr) *bandOut = result.bandOverflows;
        if (hiddenOut != nullptr) *hiddenOut = result.hiddenCards;
        for (const auto& placed : result.cards)
        {
            const auto& grp = list[(size_t) placed.card];
            if (rects != nullptr)
                rects->push_back ({ toJuceRect (placed.bounds), groupColour, grp.name });
            if (place)
                applyCard (grp, placed, sc);
            ++groupColour;
        }
        return result.height;
    };

    // The hints panel (P5): the long explanations that used to sit in the
    // toolbar's rows get their own column on the right - the spare space
    // on a large screen. The Hints toggle shows and hides it.
    //
    // P5: a window that cannot hold the column gets the drawer instead -
    // the same two texts as an overlay card over the canvas. The toggle
    // therefore has a visible effect at every size, and "on" always means
    // that the hints are on the screen. A focus view has no column either
    // (F4), so it gets the drawer as well.
    namespace resp = upic::ui_metrics::responsive;
    const bool hintsOn = showHints;
    const bool sidebarRoom = ! anyFocus
                           && getWidth() >= resp::hintsSidebarWidth
                           && getHeight() >= resp::hintsSidebarHeight;
    const bool drawerMode = hintsOn && ! sidebarRoom;
    // v1.34.1: the width follows the window (20%, 190-260dp), so a narrower
    // sidebar can buy a whole card.
    const int sidebarW = (hintsOn && sidebarRoom)
                           ? juce::jlimit (resp::hintsMinWidth, resp::hintsMaxWidth,
                                           (int) std::lround ((float) getWidth()
                                               * (float) resp::hintsWidthPercent
                                               / 100.0f))
                           : 0;

    // fit-shrink: wrapping is scale-dependent, so settle by iteration.
    // v1.34: the cards are taller than the old rows. When the minimum
    // scale is still not enough, the cards that would not fit fold to
    // their headers - from the end, so the important groups stay open.
    // The user's own fold levels are never touched; the fold is recomputed
    // on every layout, so a larger window brings the cards back.
    float s = 1.0f;
    int stripRows = 0, topH = 0;
    std::vector<char> autoCollapsed (shownGroups.size(), 0);

    auto buildEffective = [&] (bool hide) -> std::vector<FlowGroup>
    {
        std::vector<FlowGroup> out;
        out.reserve (shownGroups.size());
        for (size_t i = 0; i < shownGroups.size(); ++i)
        {
            if (autoCollapsed[i] != 0 && shownGroups[i].name != "status")
            {
                if (hide)
                    for (auto& it : shownGroups[i].items)
                    {
                        if (it.comp != nullptr)
                        {
                            it.comp->setVisible (false);
                            foldHidden.push_back (it.comp);
                        }
                        if (it.label != nullptr)
                        {
                            it.label->setVisible (false);
                            foldHidden.push_back (it.label);
                        }
                    }
                out.push_back ({ shownGroups[i].name, {}, shownGroups[i].header });
            }
            else
            {
                out.push_back (shownGroups[i]);
            }
        }

        // A card pinned from its band's 3-dot moves to the front of that same
        // band. The bands never reorder; the band's own first row is
        // guaranteed by the height allocation below, so the pinned card is
        // visible with the neighbours that fit.
        if (snapUi)
        {
            for (int bandIdx = 0; bandIdx < 4; ++bandIdx)
            {
                const auto& pin = bandPins[(size_t) bandIdx];
                if (pin.isEmpty()) continue;
                const auto it = std::find_if (out.begin(), out.end(),
                    [&] (const FlowGroup& g) { return g.name == pin; });
                if (it == out.end()) continue;
                FlowGroup moved = std::move (*it);
                out.erase (it);
                auto first = std::find_if (out.begin(), out.end(),
                    [&] (const FlowGroup& g) { return cardBand (g.name) == bandIdx; });
                out.insert (first, std::move (moved));
            }
        }
        return out;
    };

    auto toolbarHeightAt = [&] (float sc) -> int
    {
        auto area = b;
        if (sidebarW > 0)
            area.removeFromRight (sidebarW + upic::ui_metrics::sectionGap);
        int colour = 0;
        const int sr = flowStrip (stripGroups, area, sc, false, nullptr, colour);
        const auto eff = buildEffective (false);
        const int cards = layoutCards (eff, area, sc, false, nullptr, colour);
        return sr * (int) std::lround (rowH36 * sc)
               + (sr > 0 ? upic::ui_metrics::inlineGap : 0) + cards;
    };

    if (snapUi)
    {
        // Every element keeps its default size: no scale-down and no
        // automatic folding. The rows that do not fit go to the 3-dot.
        s = 1.0f;
        topH = toolbarHeightAt (s);
    }
    else
    {
    for (int iter = 0; ; ++iter)
    {
        topH = toolbarHeightAt (s);
        // The voice controls always stay a bottom row (one strip row, or
        // two when it wraps) and the two editors always share one row, side
        // by side, so the fit check leaves room for one editor height and
        // the strip's rows.
        //
        // P5: the voice controls' arrangement comes from the measured
        // budget (the engine's rule), not from the window's width against
        // its height.
        const auto arrangement = upic::layout::voiceArrangementFor (
            b.getWidth(), s);
        const bool wrappedStrip = arrangement == upic::layout::VoiceArrangement::wrappedStrip;
        // The editors' rows are reserved whether or not they are showing. The
        // toolbar's allowance is planned against the editors-shown layout, so
        // hiding an editor hands its whole row to the canvas instead of
        // unfolding cards into it: the canvas is then always taller with the
        // editors hidden than with them shown (R1.2), and the toolbar does not
        // reflow when a panel is closed.
        const int minH = topH + upic::ui_metrics::rowGap
                       + (int) std::lround (minScoreH * s)
                       // Osc|Sample|Live tab strip
                       + (int) std::lround ((float) upic::ui_metrics::tabRow * s)
                       // F6: the view bar's row comes out of the editors'
                       // height, so the canvas keeps its space
                       + (int) std::lround (minEdH * s)
                       + upic::ui_metrics::rowGap
                       + (int) std::lround ((float) upic::ui_metrics::tabRow * s)
                       + (int) std::lround (
                             (float) upic::ui_metrics::voiceStrip
                                 * s) * (wrappedStrip ? 2 : 1);
        if (minH <= b.getHeight() || iter >= resp::fitIterations) break;
        if (s > resp::minScale + 0.0001f)
        {
            s = juce::jmax (resp::minScale, s * resp::scaleStep);
            continue;
        }
        // at the minimum scale: fold a group from the end into its header
        int target = -1;
        for (int gi = (int) shownGroups.size() - 1; gi >= 0; --gi)
            if (autoCollapsed[(size_t) gi] == 0 && shownGroups[(size_t) gi].name != "status")
            {
                target = gi;
                break;
            }
        if (target < 0) break;
        autoCollapsed[(size_t) target] = 1;
    }
    }
    appLaf.uiScale = s;   // the fonts follow the layout's scale

    // D16: the waveform editor's compact opener follows the same scale.
    waveEd.setLayoutScale (s);

    // The hints' own font (P5): the text is scaled to the room the panel
    // has - the sidebar's column or the drawer's card - and the size it
    // never grows past is the app's hint size. The look and feel scales
    // the drawn size by the layout's scale, so the size here is the room
    // divided by that scale.
    auto hintFontFor = [&] (const juce::Rectangle<int>& room, int lines)
    {
        const float safeS = juce::jmax (0.2f, s);
        const auto& hint = upic::type_theme::look().hint;
        return juce::Font (upic::type_theme::options (upic::type_theme::scaled (
            hint,
            juce::jlimit (8.0f, hint.size,
                          (float) room.getHeight() / (float) juce::jmax (1, lines)
                              / safeS))));
    };

    // top toolbar block: the permanent strip and the cards; the hints get
    // the spare space on the right
    {
        int topBudget = b.getHeight();
        if (snapUi)
        {
            // The score and the editors keep their minimum heights: the
            // toolbar may not hide them. Whatever is left above them goes to
            // the band rows; rows and bands that still do not fit stay behind
            // their 3-dots. This is the same budget the ordinary layout's
            // fit check uses, read with the snap scale (1.0).
            //
            // It differs in one term: here an editor's row is counted only
            // while it is showing, where the fit check below reserves it
            // whatever the visibility. Snap mode's promise is that the
            // toolbar shows what it can and the score is not squeezed below
            // its minimum, so a closed editor's row belongs to the toolbar;
            // the ordinary layout instead spends it on the canvas, which is
            // what R1.2 measures.
            const auto arrangement = upic::layout::voiceArrangementFor (
                b.getWidth(), s);
            const bool wrappedStrip = arrangement == upic::layout::VoiceArrangement::wrappedStrip;

            const int keep = upic::ui_metrics::rowGap
                + (int) std::lround (minScoreH * s)
                + (int) std::lround ((float) upic::ui_metrics::tabRow * s)
                + (anyEditors ? (int) std::lround (minEdH * s)
                                + upic::ui_metrics::rowGap
                                + (int) std::lround ((float) upic::ui_metrics::tabRow * s)
                              : 0)
                + (int) std::lround ((float) upic::ui_metrics::voiceStrip * s)
                    * (wrappedStrip ? 2 : 1);
            topBudget = juce::jmax (0, b.getHeight() - keep);
        }
        auto top = b.removeFromTop (juce::jmin (topBudget,
                                                 topH + upic::ui_metrics::rowGap));
        toolbarBounds = top;
        toolbarGroups.clear();
        juce::Rectangle<int> sidebar;
        if (sidebarW > 0)
            sidebar = top.removeFromRight (sidebarW);
        auto area = top;
        if (sidebarW > 0)
            area.removeFromRight (upic::ui_metrics::sectionGap);  // the gap
                                                                 // between the
                                                                 // groups and
                                                                 // the sidebar

        // F5: the permanent strip is its own card row (or rows, when the
        // window is narrow), above the folding groups.
        int colour = 0;
        stripRows = flowStrip (stripGroups, area, s, false, nullptr, colour);
        const int stripH = stripRows * (int) std::lround (rowH36 * s);
        permanentStripBounds = area.removeFromTop (stripH);
        colour = 0;
        flowStrip (stripGroups, permanentStripBounds, s, true, &toolbarGroups, colour);
        if (stripH > 0) area.removeFromTop (upic::ui_metrics::inlineGap);

        // v1.34: one card per group, wrapped into rows. In snap mode a group
        // that does not fit becomes a compact chip with its own 3-dot; no
        // group is globally hidden.
        for (auto& button : bandOverflowBtns)
            if (button != nullptr) button->setVisible (false);
        for (auto& hidden : bandHiddenCards) hidden.clear();

        int cardRows = 0;
        std::vector<int> hiddenCards;
        std::vector<upic::layout::BandOverflowPlacement> bandOverflows;
        const auto cardGroups = buildEffective (true);
        const int cardsHeight = layoutCards (cardGroups, area, s, true, &toolbarGroups,
                                             colour, &cardRows, &bandOverflows,
                                             &hiddenCards);

        auto hideCard = [this] (const FlowGroup& grp)
        {
            auto hideOne = [this] (juce::Component* c)
            {
                if (c == nullptr) return;
                c->setVisible (false);
                foldHidden.push_back (c);
            };
            hideOne (grp.header);
            for (auto& it : grp.items) { hideOne (it.comp); hideOne (it.label); }
        };

        for (auto idx : hiddenCards)
        {
            if (idx < 0 || idx >= (int) cardGroups.size()) continue;
            const auto& grp = cardGroups[(size_t) idx];
            const int band = cardBand (grp.name);
            if (band >= 0 && band < 4)
                bandHiddenCards[(size_t) band].push_back (grp.name);
            hideCard (grp);
        }

        for (const auto& bo : bandOverflows)
        {
            if (bo.band < 0 || bo.band >= 4) continue;
            auto& btn = ensureBandOverflowBtn (bo.band);
            btn.setBounds (toJuceRect (bo.bounds));
            const int count = (int) bandHiddenCards[(size_t) bo.band].size();
            btn.setTooltip ("Show the cards of this band that do not fit ("
                            + juce::String (count) + ")");
            btn.setVisible (true);
            btn.toFront (false);
        }
        // Snap mode: give back whatever height the toolbar did not use, so
        // no empty band sits between the cards and the canvas/editors.
        if (snapUi)
        {
            const int usedTop = stripH
                + (stripH > 0 ? upic::ui_metrics::inlineGap : 0)
                + juce::jmax (0, cardsHeight);
            if (usedTop < top.getHeight())
            {
                b = b.withTop (b.getY() - (top.getHeight() - usedTop));
                toolbarBounds = top.withHeight (usedTop);
            }
        }
        toolbarRows = stripRows + cardRows;

        // the two explanation labels live in the sidebar now
        const bool sidebarOn = sidebarW > 0;
        matHintLab.setVisible (sidebarOn);
        kbdHintLab.setVisible (sidebarOn);
        if (sidebarOn)
        {
            toolbarGroups.push_back ({ sidebar, colour, "hints" });
            auto sb = sidebar.reduced (upic::ui_metrics::rowGap,
                                       upic::ui_metrics::inlineGap);
            const int matLines = lineCount (matHintLab.getText());
            const int kbdLines = lineCount (kbdHintLab.getText());
            const int matH = juce::jmin (sb.getHeight(),
                juce::jmax (resp::hintsLabelMinHeight,
                            matLines * resp::hintsLabelLineHeight + resp::hintsLabelPad));
            auto matRect = sb.removeFromTop (matH);
            matHintLab.setFont (hintFontFor (matRect, matLines));
            matHintLab.setBounds (matRect);
            kbdHintLab.setFont (hintFontFor (sb, kbdLines));
            kbdHintLab.setBounds (sb);
        }
    }

    // P5: the drawer - the same two hints, as an overlay card over the
    // canvas, for the window that cannot hold the sidebar. The toggle
    // that opened it closes it again.
    //
    // The drawer covers the *canvas* only: the tab strip above it (with the
    // Exit and the material tabs) and the view bar below it stay reachable,
    // so the focus view keeps its way out.
    juce::Rectangle<int> drawerArea;
    // A modal card that is open above the drawer keeps its place: the
    // drawer is an overlay, not the topmost one.
    auto modalCardOpen = [this] ()
    {
        return audioOverlay.isVisible() || settingsOverlay.isVisible()
            || clearOverlay.isVisible() || toolOptionsPopup.isVisible()
            || waveToolsPopup.isVisible()
            || envToolsPopup.isVisible()
            || groupPanel.isVisible()
            || seqPanel.isVisible() || ampTableEd.isVisible()
            || freqTableEd.isVisible() || perfView.isVisible()
            || (channelPanel != nullptr && channelPanel->isVisible())
            || (sampleExtractPanel != nullptr && sampleExtractPanel->isVisible());
    };
    auto placeHintsDrawer = [&] ()
    {
        hintsDrawer.setVisible (drawerMode && ! drawerArea.isEmpty());
        if (! hintsDrawer.isVisible()) return;
        // the drawer is drawn over the canvas (the workspace's canvases are
        // added later, so they have to be put under it). The lab workspace
        // is a full-window surface above the Performance drawer.
        if (! modalCardOpen()
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
            && activeWorkspace != Workspace::lab
#endif
           )
            hintsDrawer.toFront (false);
        hintsDrawer.setBounds (drawerArea);
        // the texts first: the card's rooms follow their line counts
        hintsDrawer.setTexts (matHintLab.getText(), kbdHintLab.getText());
        juce::Rectangle<int> matRoom, kbdRoom;
        hintsDrawer.contentRects (matRoom, kbdRoom);
        const float leading = upic::type_theme::look().hint.lineHeight;
        hintsDrawer.setFonts (hintFontFor (matRoom, lineCount (matHintLab.getText())),
                              hintFontFor (kbdRoom, lineCount (kbdHintLab.getText())),
                              leading, leading);
    };

    // bottom: waveform editor | envelope editor | voice buttons
    //
    // F4: a focus view short-circuits all of this - the focused panel takes
    // the whole area below the toolbar, the other panels and the groups go.
    // The branch is placed after the helpers (the editor placement and the
    // tab strip), so both paths use the same code.
    // R1.2: the editor column's geometry (the bank row, the preset row and
    // the editor) comes from BottomLayoutEngine; this applies it.
    auto applyEditorLayout = [&] (const upic::layout::EditorColumnLayout& ed,
                                  juce::Component& editor, LibraryManager& manager,
                                  juce::Component* const* btns,
                                  juce::Component* focusBtn,
                                  juce::TextButton& overflowBtn,
                                  std::vector<juce::Component*>& hiddenOut)
    {
        manager.setBounds (toJuceRect (ed.manager));
        if (focusBtn != nullptr)
            focusBtn->setBounds (toJuceRect (ed.focusButton));

        hiddenOut.clear();
        for (size_t i = 0; i < ed.buttons.size(); ++i)
        {
            if (btns[i] == nullptr) continue;
            if (ed.buttons[i].w <= 0)
            {
                btns[i]->setVisible (false);
                hiddenOut.push_back (btns[i]);
            }
            else
            {
                btns[i]->setVisible (true);
                btns[i]->setBounds (toJuceRect (ed.buttons[i]));
            }
        }

        // The row's own 3-dot: the presets that do not fit move there.
        overflowBtn.setVisible (ed.hasOverflow);
        if (ed.hasOverflow)
        {
            overflowBtn.setBounds (toJuceRect (ed.overflow));
            overflowBtn.toFront (false);
        }

        editor.setBounds (toJuceRect (ed.editor));
    };

    // v1.8 one strip directly above the canvas: each material is a tab and
    // its own canvas layer - Osc | Sample | Live - with the v1.7 view
    // toggles at the right end of the same strip. R1.2: the geometry is the
    // engine's; the visibility rules stay here.
    auto applyTabStrip = [&] (const upic::layout::TabStripLayout& tabs)
    {
        // P3: a cell that does not fit is hidden, not clipped - and a hidden
        // cell keeps its last bounds (a crushed cell would look like a
        // broken one).
        auto put = [] (juce::Component& c, const upic::layout::Rect& r, bool visible)
        {
            if (visible) c.setBounds (toJuceRect (r));
            c.setVisible (visible);
        };

        put (matOscTog,    tabs.osc,       tabs.oscVisible);
        put (matSampleTog, tabs.sample,    tabs.sampleVisible);
        put (matLiveTog,   tabs.live,      tabs.liveVisible);
        put (matPmTog,     tabs.pm,        tabs.pmVisible);
        put (matBankTog,   tabs.bank,      tabs.bankVisible);   // U9h
        // F4: the score's focus button sits at the right end of the score's
        // own row (the canvas may not be covered by a control - the layout
        // is a pure tiling).
        put (scoreFocusBtn, tabs.scoreFocus, tabs.scoreFocusVisible);
        put (hintsTog,   tabs.hints,   tabs.hintsVisible);
        put (envTog,     tabs.env,     tabs.envVisible);
        put (waveTog,    tabs.wave,    tabs.waveVisible);
        // WP9: the workspace toggle sits with the other view toggles
        put (workspaceBtn, tabs.workspace, tabs.workspaceVisible);
        // v1.21: the arc list toggle sits with the other view toggles
        put (arcListBtn, tabs.arcList, tabs.arcListVisible);

        // Snap mode: the strip's own 3-dot lists the cells that did not
        // fit - the view toggles (Arcs, Workspace, Wave, Env, Hints) and
        // any material tab - so none of them disappears without a way back.
        tabHiddenButtons.clear();
        tabOverflowBtn.setVisible (false);
        if (snapUi && tabs.overflowVisible)
        {
            tabOverflowBtn.setBounds (toJuceRect (tabs.overflow));
            tabOverflowBtn.setVisible (true);
            tabOverflowBtn.toFront (false);
            auto addHidden = [&] (juce::Component& c, bool visible)
            {
                if (! visible) tabHiddenButtons.push_back (&c);
            };
            addHidden (matOscTog,    tabs.oscVisible);
            addHidden (matSampleTog, tabs.sampleVisible);
            addHidden (matLiveTog,   tabs.liveVisible);
            addHidden (matPmTog,     tabs.pmVisible);
            addHidden (matBankTog,   tabs.bankVisible);   // U9h
            addHidden (arcListBtn,   tabs.arcListVisible);
            addHidden (workspaceBtn, tabs.workspaceVisible);
            addHidden (waveTog,      tabs.waveVisible);
            addHidden (envTog,       tabs.envVisible);
            addHidden (hintsTog,     tabs.hintsVisible);
        }
    };

    juce::Component* wbtns[8] = { &wSine, &wSaw, &wSqr, &wTri, &wNoise, &wSmooth, &wNorm, &waveAsEnvBtn };
    juce::Component* ebtns[6] = { &eFlat, &ePerc, &eSwell, &eGate, &eStr, &envAsWaveBtn };

    // P3: the preset rows' cells are measured, not hand-tuned: the shape
    // presets take the compact role's width (their miniature shape with the
    // caption under it) and the convert button takes the dense row's.
    auto presetIdeals = [this] (juce::Component* const* buttons, int count)
    {
        std::vector<int> ideals;
        ideals.reserve ((size_t) count);
        for (int i = 0; i < count; ++i)
        {
            juce::String caption;
            if (auto* button = dynamic_cast<juce::TextButton*> (buttons[i]))
                caption = button->getButtonText();
            ideals.push_back (appLaf.designWidthFor (buttons[i], caption));
        }
        return ideals;
    };
    std::vector<int> widealDp = presetIdeals (wbtns, 8);
    std::vector<int> eidealDp = presetIdeals (ebtns, 6);

    // Snap mode: every button of an editor's rows shares one width - the
    // widest caption's design width - so Sine/Saw/.../As env, Focus and the
    // bank commands (New, Dup, Rename, Delete, Unique, Publish) read evenly.
    int waveUniformDp = 0, envUniformDp = 0;
    waveLib.setSnapMode (snapUi);
    envLib.setSnapMode (snapUi);
    if (snapUi)
    {
        auto uniformise = [&] (std::vector<int>& ideals, juce::TextButton& focus,
                               LibraryManager& lib) -> int
        {
            int m = 0;
            for (int v : ideals) m = juce::jmax (m, v);
            m = juce::jmax (m, appLaf.designWidthFor (&focus, focus.getButtonText()));
            m = juce::jmax (m, appLaf.designWidthFor (&focus, "Exit"));
            m = juce::jmax (m, lib.commandUniformWidthDp());
            if (m > 0)
            {
                for (auto& v : ideals) v = m;
                lib.setUniformCommandWidth (m);
            }
            return m;
        };
        waveUniformDp = uniformise (widealDp, waveFocusBtn, waveLib);
        envUniformDp  = uniformise (eidealDp, envFocusBtn, envLib);
    }

    // --- F4: the focus view ---------------------------------------------
    if (focusedPanel != FocusPanel::none)
    {
        const bool focusScore = focusedPanel == FocusPanel::score;
        const bool focusWave  = focusedPanel == FocusPanel::wave;
        const bool focusEnv   = focusedPanel == FocusPanel::env;

        // the panels that are not focused go; the focus buttons of the
        // hidden panels go with them (the focused one says Exit).
        waveEd.setVisible (false); envEd.setVisible (false);
        wavePresetOverflowBtn.setVisible (false);
        envPresetOverflowBtn.setVisible (false);
        tabOverflowBtn.setVisible (false);
        tabHiddenButtons.clear();
        waveLib.setVisible (false); envLib.setVisible (false);
        for (auto* w : wbtns) w->setVisible (false);
        for (auto* eb : ebtns) eb->setVisible (false);
        scoreFocusBtn.setVisible (focusScore);
        waveFocusBtn.setVisible (focusWave);
        envFocusBtn.setVisible (focusEnv);
        score.setVisible (focusScore);
        arcListPanel.setVisible (false);
        workspaceBtn.setVisible (false);
        voiceLab.setVisible (false);
        assignBtn.setVisible (false);
        delArcBtn.setVisible (false);
        muteArcBtn.setVisible (false);
        dupArcBtn.setVisible (false);
        selectAllBtn.setVisible (false);
        matHintLab.setVisible (false);
        kbdHintLab.setVisible (false);

        if (focusScore)
        {
            // the material tabs belong to the score: they stay with it. The
            // view toggles of the other surfaces (Wave, Env, Arcs, Workspace)
            // are dead there, so they go; Hints is live and stays.
            b.removeFromBottom (upic::ui_metrics::rowGap);
            const auto tabs = upic::layout::layoutTabStrip (
                toEngineRect (b.removeFromTop ((int) std::lround (
                    (float) upic::ui_metrics::tabRow * s))), s, tabWidths);
            applyTabStrip (tabs);
            // P3: the engine's decision stands - a cell that did not fit is
            // hidden, not clipped.
            matOscTog.setVisible (tabs.oscVisible);
            matSampleTog.setVisible (tabs.sampleVisible);
            matLiveTog.setVisible (tabs.liveVisible);
            hintsTog.setVisible (tabs.hintsVisible);
            waveTog.setVisible (false);
            envTog.setVisible (false);
            arcListBtn.setVisible (false);
            workspaceBtn.setVisible (false);
            // F6: the view bar keeps its own row, under the canvas
            viewBar.setVisible (true);
            viewBar.setLayoutScale (s);
            viewBar.setSnapMode (snapUi);
            viewBar.setBounds (b.removeFromBottom ((int) std::lround (
                (float) upic::ui_metrics::tabRow * s)));
            score.setBounds (b);
            // P5: the hints drawer covers the focused canvas - the tab
            // strip above it keeps the Exit and the material tabs.
            drawerArea = b;
            placeHintsDrawer();
        }
        else
        {
            // the editors have no material tabs - the whole area is theirs
            matOscTog.setVisible (false); matSampleTog.setVisible (false);
            matLiveTog.setVisible (false); matPmTog.setVisible (false);
            hintsTog.setVisible (false); envTog.setVisible (false);
            waveTog.setVisible (false); arcListBtn.setVisible (false);
            scoreFocusBtn.setVisible (false);
            viewBar.setVisible (false);
            // P5: the hints toggle is hidden here, so the drawer has
            // nothing to show and stays closed.
            drawerArea = {};
            placeHintsDrawer();
            if (focusWave)
            {
                waveEd.setVisible (true); waveLib.setVisible (true);
                for (auto* w : wbtns) w->setVisible (true);
                applyEditorLayout (upic::layout::layoutEditorColumn (
                                       toEngineRect (b), s, widealDp, true, snapUi, 34,
                                       waveUniformDp),
                                   waveEd, waveLib, wbtns, &waveFocusBtn,
                                   wavePresetOverflowBtn, waveHiddenPresets);
            }
            else
            {
                envEd.setVisible (true); envLib.setVisible (true);
                for (auto* eb : ebtns) eb->setVisible (true);
                applyEditorLayout (upic::layout::layoutEditorColumn (
                                       toEngineRect (b), s, eidealDp, true, snapUi, 34,
                                       envUniformDp),
                                   envEd, envLib, ebtns, &envFocusBtn,
                                   envPresetOverflowBtn, envHiddenPresets);
            }
        }

        // P1: a focus view is one canvas. Take the workspace surfaces down
        // exactly as the normal layout's closed branch does, but leave the
        // focused canvas where the focus path placed it. The workspaceOpen
        // flag is untouched, so the workspace returns when the focus ends.
        workspace.setBounds ({});
        workspaceSplitter.setVisible (false);
        for (auto& c : workspaceScores)
            if (c != nullptr) c->setVisible (false);

        layoutOverlays (s);
        repaint();
        return;
    }

    // R1.2: the whole bottom half - the editor height budget, the view bar,
    // the editor columns, the voice controls, the tab strip, the arc list
    // and the canvas - is BottomLayoutEngine's. This method builds the plain
    // specification and applies the result.
    upic::layout::BottomLayoutConstraints bottomSpec;
    bottomSpec.area = toEngineRect (b);
    bottomSpec.scale = s;
    bottomSpec.waveEditor = waveEditorShown();
    bottomSpec.envelopeEditor = envelopeEditorShown();
    bottomSpec.arcList = showArcList;
    bottomSpec.workspace = workspaceOpen && ! anyFocus;
    bottomSpec.workspaceSplit = workspace.getSplit();
    bottomSpec.waveIdealsDp = widealDp;
    bottomSpec.envelopeIdealsDp = eidealDp;
    bottomSpec.snap = snapUi;
    bottomSpec.presetOverflowWidthDp = 34;
    bottomSpec.waveUniformWidthDp = waveUniformDp;
    bottomSpec.envelopeUniformWidthDp = envUniformDp;
    bottomSpec.tabWidths = tabWidths;
    const auto bottom = upic::layout::layoutBottom (bottomSpec);

    // F6: the view bar sits between the canvas and the editors. When the
    // editors are there, its row comes out of their height, so the canvas
    // keeps the space it had; when they are hidden, the row comes out of
    // the canvas's own area (there is nothing else to give).
    viewBar.setVisible (true);
    viewBar.setLayoutScale (s);
    viewBar.setSnapMode (snapUi);
    viewBar.setBounds (toJuceRect (bottom.viewBar));

    wavePresetOverflowBtn.setVisible (false);
    envPresetOverflowBtn.setVisible (false);
    waveEd.setVisible(waveEditorShown());
    waveLib.setVisible(waveEditorShown());
    for (auto* w : wbtns) w->setVisible(waveEditorShown());
    if (waveEditorShown()) applyEditorLayout (bottom.waveEditor, waveEd, waveLib, wbtns,
                                                  &waveFocusBtn, wavePresetOverflowBtn,
                                                  waveHiddenPresets);

    envEd.setVisible(envelopeEditorShown());
    envLib.setVisible(envelopeEditorShown());
    for (auto* eb : ebtns) eb->setVisible(envelopeEditorShown());
    if (envelopeEditorShown()) applyEditorLayout (bottom.envelopeEditor, envEd, envLib, ebtns,
                                                  &envFocusBtn, envPresetOverflowBtn,
                                                  envHiddenPresets);

    // F4: leaving a focus view restores everything the focus hid.
    score.setVisible (true);
    voiceLab.setVisible (true);
    assignBtn.setVisible (true);
    delArcBtn.setVisible (true);
    muteArcBtn.setVisible (true);
    dupArcBtn.setVisible (true);
    selectAllBtn.setVisible (true);
    matOscTog.setVisible (true); matSampleTog.setVisible (true);
    matLiveTog.setVisible (true); hintsTog.setVisible (true);
    envTog.setVisible (true); waveTog.setVisible (true);
    // the focus buttons: the panels carry their own
    scoreFocusBtn.setVisible (true);
    waveFocusBtn.setVisible (waveEditorShown());
    envFocusBtn.setVisible (envelopeEditorShown());

    // voice controls: the engine already chose the side column (portrait
    // with editors) or the slim strip
    voiceLab.setBounds (toJuceRect (bottom.voice.label));
    assignBtn.setBounds (toJuceRect (bottom.voice.assign));
    delArcBtn.setBounds (toJuceRect (bottom.voice.del));
    muteArcBtn.setBounds (toJuceRect (bottom.voice.mute));
    dupArcBtn.setBounds (toJuceRect (bottom.voice.dup));
    selectAllBtn.setBounds (toJuceRect (bottom.voice.selectAll));

    // v1.8 one strip directly above the canvas: each material is a tab and
    // its own canvas layer - Osc | Sample | Live - with the v1.7 view
    // toggles at the right end of the same strip
    applyTabStrip (bottom.tabStrip);
    workspaceBtn.setVisible (! anyFocus && bottom.tabStrip.workspaceVisible);   // WP9

    // v1.21: the arc list takes the right side of the canvas
    // P5: "on" means visible. When the canvas cannot keep its minimum
    // beside the panel, the panel is not shown and the toggle is turned
    // off - it never reads "on" with an empty space where the panel was.
    arcListFits = bottom.arcListFits;
    if (! bottom.arcListVisible && showArcList)
    {
        showArcList = false;
        arcListBtn.setToggleState (false, juce::dontSendNotification);
        arcListDirty = true;
        flash ("Not enough room for the arc list - make the window wider");
    }
    if (bottom.arcListVisible)
    {
        arcListPanel.setBounds (toJuceRect (bottom.arcList));
        arcListPanel.setVisible (true);
    }
    else
    {
        arcListPanel.setVisible (false);
    }

    // WP9: the workspace takes the canvas area when it is open: its
    // canvases stand side by side, and the app's own canvas is the first
    // of them. The focus view is one canvas, so the workspace waits there.
    const auto canvas = toJuceRect (bottom.canvas);
    // P5: the hints drawer covers the canvas (the workspace's canvases
    // included) when the window cannot hold the hints column.
    drawerArea = canvas;
    placeHintsDrawer();
    if (workspaceOpen && ! anyFocus)
    {
        workspace.setBounds (canvas);
        const auto origin = workspace.getPosition();
        for (int i = 0; i < workspace.canvasCount(); ++i)
        {
            if (auto* c = workspace.canvas (i))
            {
                const auto r = workspace.boundsForCanvas (i);
                c->setBounds (r.translated (origin.x, origin.y));
                c->setVisible (true);
            }
        }
        // the divider stands where the split is
        workspaceSplitter.setArea (canvas);
        workspaceSplitter.setBounds (toJuceRect (bottom.splitter));
        workspaceSplitter.setVisible (true);
        workspace.repaint();
    }
    else
    {
        workspace.setBounds ({});
        workspaceSplitter.setVisible (false);
        for (auto& c : workspaceScores)
            if (c != nullptr) c->setVisible (false);
        score.setBounds (canvas);
    }

    // v1.30 (5.3 refactor): the overlay cards have their own method.
    layoutOverlays (s);

    // P3: the tooltip rule. Every control knows its final width now, so
    // the captions that do not fit can be given their whole text back in
    // the tooltip.
    ensureCaptionTooltips();

    // v1.33.3: the toolbar cards are painted by this component, not by the
    // controls. A layout change triggered from a toggle (Hints, Wave, Env)
    // moves the controls but does not invalidate the card rectangles, so the
    // old cards stayed behind until the window was resized. Repaint the whole
    // component after every layout pass.
    repaint();
}

//==============================================================================
// P3: the tooltip rule.
//
// A caption that does not fit its control is ellipsized by the look and feel
// (one line, never wrapped), so the user has to be able to read it another
// way: the tooltip carries the whole caption. A control that already has a
// tooltip keeps it - the caption is added to it, not swapped for it.
//
// P7: the rule itself lives in Source/UpicCaptionTooltips.h, because the
// workbench and the composition laboratory run the same one. This is the
// shell's own call of it.
void MainComponent::ensureCaptionTooltips()
{
    captionTooltipRule.apply (*this, &appLaf);
}

//==============================================================================
// WP9: the scrub preview.
//
// The canvas that is being scrubbed moves the app's ONE transport, so the
// material view shows where the sound is. The app's own canvas and the
// workspace's canvases share this one path - there is no second transport.
void MainComponent::handleScrubPreview (double t)
{
    const double nowMs = juce::Time::getMillisecondCounterHiRes();
    double rate = 1.0;
    if (lastScrubMs > 0.0 && std::abs(t - lastScrubT) > 1e-9)
    {
        const double dt = t - lastScrubT;
        const double dms = nowMs - lastScrubMs;
        if (dms > 1.0)
            rate = juce::jlimit(-8.0, 8.0, dt / (dms / 1000.0));
    }
    if (std::abs(rate) < 0.25)
        rate = (t >= lastScrubT) ? 1.0 : -1.0;
    lastScrubT = t;
    lastScrubMs = nowMs;
    if (!transportActive() && scrubAudition)
        claimScrubPreviewRoute (t, rate);
    // reflect scrub position in the material view
    double frac = -1.0;
    if (drawMatMode == 1)
    {
        const juce::ScopedLock sl(dataLock);
        for (auto& a : curPage().arcs)
        {
            if (a.mode != 1) continue;
            if (t < a.startTime() || t > a.endTime()) continue;
            int si = -1;
            for (size_t i = 0; i < sampleSlots.size(); ++i)
                if (sampleSlots[i].id == a.sampleId && sampleSlots[i].loaded()) { si = (int) i; break; }
            if (si < 0) break;
            const auto& slot = sampleSlots[(size_t) si];
            double sd = slot.durationSec();
            if (sd <= 0.0) break;
            // M5: the material's Ref is the slot's (the material's base
            // pitch) - the same one the engine uses, so the marker in
            // the material view sits where the sound is.
            double ref = juce::jmax(1.0, slot.refFreq > 0.0 ? slot.refFreq : a.refFreq);
            const int tabMode = upic::sample_material::pitchModeForItemId (samplePitchBox.getSelectedId());
            bool arcMapped = (a.pitchMode >= 0) ? (a.pitchMode == 1 || a.pitchMode == 2)
                                                : (tabMode == 1 || tabMode == 2);
            double arcDur = juce::jmax(1.0e-6, a.endTime() - a.startTime());
            double progress = juce::jlimit(0.0, 1.0, (t - a.startTime()) / arcDur);
            double pos = arcMapped ? progress * sd
                                   : UpicEngine::scrubMaterialPos(a, t, ref, sd,
                                             curPage().spaceMap (a.space));
            frac = std::fmod(pos, sd) / sd;
            break;
        }
    }
    waveEd.setPlayhead(frac);
}

//==============================================================================
// WP9: the multi-page workspace.
//
// The workspace shows 2..4 pages side by side, each on its own canvas, all
// of them following the app's ONE transport - there is no second transport
// and no second clock. The page the transport plays is marked, so the
// musician knows where the sound comes from.
bool MainComponent::setWorkspaceOpen (bool on, const std::vector<int>& pageList, double split)
{
    if (on == workspaceOpen) return workspaceOpen;

    if (on)
    {
        // a workspace needs two pages to show: every canvas shows a
        // different one
        const int pageCount = (int) pages.size();
        if (pageCount < PageWorkspace::kMinCanvases)
        {
            flash ("A workspace needs at least two pages - add a page first");
            workspaceBtn.setToggleState (false, juce::dontSendNotification);
            return false;
        }

        // the pages: the ones that were given (a piece's own layout), or
        // the current page and the next ones
        workspacePages.clear();
        const bool given = (int) pageList.size() >= PageWorkspace::kMinCanvases
                        && (int) pageList.size() <= PageWorkspace::kMaxCanvases;
        if (given)
        {
            for (int p : pageList)
                if (p >= 0 && p < pageCount) workspacePages.push_back (p);
        }
        else
        {
            const int count = juce::jmin (PageWorkspace::kMaxCanvases, pageCount);
            for (int i = 0; i < count; ++i)
                workspacePages.push_back ((currentPage + i) % pageCount);
        }
        if ((int) workspacePages.size() < PageWorkspace::kMinCanvases)
        {
            flash ("A workspace needs at least two pages - add a page first");
            workspaceBtn.setToggleState (false, juce::dontSendNotification);
            return false;
        }

        workspace.setSplit (split);
        buildWorkspaceCanvases();
        bindWorkspacePages();
    }
    else
    {
        // the workspace is closed: no canvas carries the mark
        workspace.clearMarks();
        for (auto& c : workspaceScores)
            if (c != nullptr) c->setVisible (false);
    }

    workspaceOpen = on;
    workspaceBtn.setToggleState (on, juce::dontSendNotification);
    updateWorkspaceMarker();
    resized();
    return workspaceOpen;
}

void MainComponent::buildWorkspaceCanvases()
{
    const int count = (int) workspacePages.size();

    // the app's own canvas is the first one; the workspace adds the others
    while ((int) workspaceScores.size() < count - 1)
    {
        auto ed = std::make_unique<ScoreEditor>();
        wireWorkspaceCanvas (*ed);
        addAndMakeVisible (ed.get());
        ed->setVisible (false);
        workspaceScores.push_back (std::move (ed));
    }
    while ((int) workspaceScores.size() > count - 1)
    {
        auto& c = workspaceScores.back();
        removeChildComponent (c.get());
        workspaceScores.back()->setLiveAudition (false);
        workspaceScores.pop_back();
    }

    std::vector<ScoreEditor*> all;
    all.push_back (&score);
    for (auto& c : workspaceScores)
        all.push_back (c.get());
    workspace.setCanvases (all);

    // the divider stands above the canvases (it is a thin strip on their
    // border)
    workspaceSplitter.toFront (false);

    // the canvases start like the app's own canvas: the same tool, the
    // same voice, the same magnet and the same material layer
    for (auto& c : workspaceScores)
    {
        if (c == nullptr) continue;
        ScoreEditor& ed = *c;
        ed.setTool (score.getTool());
        ed.setLayer (score.getLayer());
        ed.setShowGrid (! canvasLayersHidden);
        ed.setShowHints (showHints && ! canvasLayersHidden);
        ed.setShowGuides (! canvasLayersHidden);
        ed.setRecordPressure (recordPressure);
        ed.setSieve (sieveOn, sieveM, sieveR);
        ed.setStickiness (stickiness);
        ed.setTimeGrid (timeGrid);
        ed.setTuning (tuning);
        ed.setFineDrawing (score.getFineDrawing());
        ed.setSnapToGeometry (score.getSnapToGeometry());
        ed.sampleDurations = score.sampleDurations;
    }
}

void MainComponent::bindWorkspacePages()
{
    // every canvas is bound to its own page. The pages vector can move
    // (a page is added, duplicated or deleted), so the pointers are made
    // again whenever the model says so.
    std::vector<ScoreEditor*> all;
    all.push_back (&score);
    for (auto& c : workspaceScores)
        all.push_back (c.get());
    workspace.setCanvases (all);

    // U8: the band over the canvases is the piece, in the order the piece
    // carries it. It is read from the same vector the canvases are bound to
    // just below, so a page added, duplicated or dropped is on the axis the
    // moment the model says so - and the band keeps no pointer into that
    // vector, so the vector moving cannot leave it stale.
    std::vector<double> pieceSeconds;
    pieceSeconds.reserve (pages.size());
    for (const auto& p : pages) pieceSeconds.push_back (p.durationSec);
    workspace.setPieceDurations (pieceSeconds);
    // the same playhead the canvases read, so the band cannot drift from the
    // page that makes the sound
    workspace.setPlayheadSource ([this]{ return transportActive()
                                             ? applicationAudio->playheadPublished.load (std::memory_order_relaxed)
                                             : playheadSec; });

    for (int i = 0; i < workspace.canvasCount(); ++i)
    {
        auto* ed = workspace.canvas (i);
        if (ed == nullptr) continue;
        // the page each canvas shows is the app's own list - the list is
        // what the piece carries
        const int page = (i < (int) workspacePages.size()) ? workspacePages[(size_t) i] : -1;
        if (page < 0 || page >= (int) pages.size()) continue;
        workspace.setPageForCanvas (i, page);
        // The app's own canvas is the workspace's first canvas: it shows
        // the current page (the page the transport plays), and
        // refreshScoreBinding binds it - binding it again here would
        // clear its selection.
        if (i == 0) continue;
        ed->bind (&pages[(size_t) page], &waveforms, &playheadSec, [this]{
            markModelChanged(); updateStatus(); refreshBoxes(); });
    }
    workspace.updateMarks();
}

void MainComponent::wireWorkspaceCanvas (ScoreEditor& ed)
{
    wireDrawingFeedback (ed);
    ed.setReferenceSource (&pages, &referenceLayer);
    // every editor mutates the same model the timer copies into the audio
    // snapshot, so they all share the message-thread model lock
    ed.setModelLock (&dataLock);
    // the transport is the app's: the workspace's canvases follow the same
    // playhead, and a scrub on one of them moves the same playhead
    ed.setPlayheadSource (
        [this]{ return transportActive()
                        ? applicationAudio->playheadPublished.load(std::memory_order_relaxed)
                        : playheadSec; },
        [this](double t){ seekPlayhead(t); });
    ed.onScrubPreview = [this](double t){ handleScrubPreview (t); };
    ed.onScrubFreezeStart = [this](double t){
        if (scrubAudition)
            claimScrubFreezeRoute (t);
    };
    ed.onScrubFreezeStop = [this](){
        updateScrubFreezeStop (juce::Time::getMillisecondCounterHiRes()
                               + (double) applicationAudio->scrubTailMs.load (std::memory_order_relaxed));
    };
    ed.onScrubFreezeCancel = [this](){
        cancelScrubFreezeRoute();
        waveEd.setPlayhead(-1.0);
    };
    ed.onScrubDragRelease = [](double /*t*/){
        // intentionally no-op: releasing a drag does not start playback
    };
    // the undo transaction (one gesture, one step)
    ed.onEditStart = [this](const juce::String& what){
        beginEdit (what);
        smoothGestureEdit = false;
    };
    ed.onEditEnd = [this]{
        endEdit();
        // L2: keep a drag's continuous handover across the release.
        publishModelSnapshot (smoothGestureEdit);
        smoothGestureEdit = false;
    };
    // R5.5: the gesture's third exit - a cancelled gesture closes its
    // transaction without keeping it.
    ed.onEditCancel = [this]{
        cancelEdit();
        publishModelSnapshot();
        smoothGestureEdit = false;
    };
    ed.onModelEdited = [this]{
        markModelChanged();
        smoothGestureEdit = true;
        if (! (applicationAudio->muteWhileDragging.load (std::memory_order_relaxed)
               && applicationAudio->arcEditing.load (std::memory_order_relaxed)))
            publishModelSnapshot (true);
    };
    ed.onNotice = [this](const juce::String& m){ flash (m); };
    ed.onUndo = [this]{ undo(); };
    ed.onRedo = [this]{ redo(); };
    // the canvas keeps its own selection: it does not drive the app's
    // controls, so two canvases cannot talk over each other
    ed.onSelect = [] (int){};
    ed.onArcEditingChanged = [this](bool editing)
    {
        applicationAudio->arcEditing.store (editing, std::memory_order_relaxed);
    };
}

void MainComponent::updateWorkspaceMarker()
{
    if (! workspaceOpen) return;

    // The app's own canvas is the workspace's first canvas and it always
    // shows the current page - the page the transport plays. So when the
    // current page changes, the list rotates: the new page takes the
    // first place and the others follow. Every canvas keeps a different
    // page that way.
    bool changed = false;
    const auto at = std::find (workspacePages.begin(), workspacePages.end(), currentPage);
    if (at != workspacePages.end())
    {
        if (at != workspacePages.begin())
        {
            const int p = *at;
            workspacePages.erase (at);
            workspacePages.insert (workspacePages.begin(), p);
            changed = true;
        }
    }
    else if (! workspacePages.empty())
    {
        // a page that is not in the workspace takes the first place
        workspacePages.insert (workspacePages.begin(), currentPage);
        if ((int) workspacePages.size() > PageWorkspace::kMaxCanvases)
            workspacePages.pop_back();
        changed = true;
    }
    if (changed) bindWorkspacePages();

    // the page the transport plays is the one that is marked
    workspace.setActivePage (currentPage);
    workspace.updateMarks();
    workspace.repaint();
}

void MainComponent::layoutOverlays (float s)
{
    // M40: the workbench is a right sidebar, not a full-window cover. When it
    // is visible the shell surfaces take the left area and the workbench gets
    // the right column; when it is closed everything uses the full window.
    auto shellArea = shellContentBounds();
    freqTableEd.setBounds (shellArea);
    ampTableEd.setBounds (shellArea);
    groupPanel.setBounds (shellArea);
    seqPanel.setBounds (shellArea);
    perfView.setBounds (shellArea);   // WP8
    if (channelPanel != nullptr) channelPanel->setBounds (shellArea); // WP6.4
    // WP7: the sample extraction panel is lazy, so it has no bounds until
    // it has been built once.
    if (sampleExtractPanel) sampleExtractPanel->setBounds (shellArea);

    // D2: the drawing tools' options card (full-window backdrop + card).
    toolOptionsPopup.setBounds (shellArea);

    // D16: the waveform editor's tools card (the same full-window shell).
    waveToolsPopup.setBounds (shellArea);

    // D17: the envelope editor's tools card (the same full-window shell).
    envToolsPopup.setBounds (shellArea);

    // v1.7 audio settings overlay: full-window backdrop + centred card
    audioOverlay.setBounds (shellArea);
    if (audioSelector != nullptr && audioOverlay.isVisible())
    {
        // R1.3: the card's contents are the overlay engine's.
        // P5: every overlay's contents follow the layout's scale.
        const auto card = upic::layout::layoutAudioOverlay (
            toEngineRect (audioOverlay.cardRect()), s);
        audioOkBtn.setBounds (toJuceRect (card.okButton));
        audioSelector->setBounds (toJuceRect (card.selector));
    }

    // v1.30 (UPIC-54): MIDI + OSC settings overlay.
    settingsOverlay.setBounds (shellArea);

    // P2/H9 M1: the Guerrero workbench sidebar.
#if GUERRERO_INTEGRATION
    const int sidebarW = workbenchSidebarWidth();
    workbenchSplitter.setVisible (sidebarW > 0);
    if (sidebarW > 0)
    {
        auto side = getLocalBounds().removeFromRight (sidebarW);
        guerreroWorkbench.setBounds (side);
        guerreroWorkbench.toFront (false);
        workbenchSplitter.setBounds (side.getX() - 3, 0, 6, getHeight());
        workbenchSplitter.toFront (false);
    }
    else
    {
        guerreroWorkbench.setBounds (getLocalBounds());
    }
    // W7: the Performance generator sidebar follows the same dock policy.
    {
        const int generatorW = generatorSidebarWidth();
        generatorSplitter.setVisible (generatorW > 0);
        if (generatorW > 0)
        {
            auto side = getLocalBounds().removeFromRight (generatorW);
            generatorSidebar.setBounds (side);
            generatorSplitter.setBounds (side.getX() - 3, 0, 6, getHeight());
            generatorSidebar.toFront (false);
            generatorSplitter.toFront (false);
        }
        else if (generatorSidebar.isVisible())
        {
            generatorSidebar.setBounds (getLocalBounds());
            generatorSidebar.toFront (false);
        }
    }
#if UPIC_LAB_WORKSPACE
    // Phase 3: the lab workspace is a full-window child of the shell; while
    // the workbench sidebar is open it takes the left area beside it.
    if (labWorkspace != nullptr)
        labWorkspace->setBounds (shellArea);
    // W6: in sheet mode the workbench covers the whole window; keep it above
    // the lab when the layout runs again.
    if (sidebarW <= 0 && guerreroWorkbench.isVisible())
        guerreroWorkbench.toFront (false);
#endif
#endif

    // M38: a layout pass while the amplitude-table or arc-group overlay is
    // open can lift the toolbar's overflow 3-dot buttons above it; put the
    // open overlay back on top so no background control receives hover.
    if (ampTableEd.isVisible()) ampTableEd.toFront (true);
    if (groupPanel.isVisible()) groupPanel.toFront (true);

    if (settingsOverlay.isVisible())
    {
        // R1.3: the card's contents are the overlay engine's.
        const auto card = upic::layout::layoutSettingsOverlay (
            toEngineRect (settingsOverlay.cardRect()), s);
        settingsOkBtn.setBounds (toJuceRect (card.ok));
        oscApplyBtn.setBounds (toJuceRect (card.apply));

        midiSectionLab.setBounds (toJuceRect (card.midiSection));
        midiDevLab.setBounds (toJuceRect (card.midiDeviceLabel));
        midiDevBox.setBounds (toJuceRect (card.midiDeviceBox));
        midiActLab.setBounds (toJuceRect (card.midiActivity));
        midiGainLab.setBounds (toJuceRect (card.midiGainLabel));
        midiLearnGain.setBounds (toJuceRect (card.midiLearnGain));
        midiBindGainLab.setBounds (toJuceRect (card.midiBindGain));
        midiIntLab.setBounds (toJuceRect (card.midiIntervalLabel));
        midiLearnInt.setBounds (toJuceRect (card.midiLearnInterval));
        midiBindIntLab.setBounds (toJuceRect (card.midiBindInterval));
        midiScrubLab.setBounds (toJuceRect (card.midiScrubLabel));
        midiLearnScrub.setBounds (toJuceRect (card.midiLearnScrub));
        midiBindScrubLab.setBounds (toJuceRect (card.midiBindScrub));
        midiTransportLab.setBounds (toJuceRect (card.midiTransportLabel));
        midiLearnTransport.setBounds (toJuceRect (card.midiLearnTransport));
        midiBindTransportLab.setBounds (toJuceRect (card.midiBindTransport));

        oscSectionLab.setBounds (toJuceRect (card.oscSection));
        oscStatusLab.setBounds (toJuceRect (card.oscStatus));
        oscOnBtn.setBounds (toJuceRect (card.oscOn));
        oscPortLab.setBounds (toJuceRect (card.oscPortLabel));
        oscPortSlider.setBounds (toJuceRect (card.oscPortSlider));
        oscMcBtn.setBounds (toJuceRect (card.oscMulticast));
        oscGroupLab.setBounds (toJuceRect (card.oscGroupLabel));
        oscGroupEdit.setBounds (toJuceRect (card.oscGroupEdit));
        oscMcPortLab.setBounds (toJuceRect (card.oscMulticastPortLabel));
        oscMcPortSlider.setBounds (toJuceRect (card.oscMulticastPortSlider));
    }

    // v1.27: the clear warning overlay (full-window backdrop + card)
    clearOverlay.setBounds (shellArea);
    if (clearOverlay.isVisible())
    {
        // R1.3: the card's contents are the overlay engine's.
        // P5: every overlay's contents follow the layout's scale.
        const auto card = upic::layout::layoutClearOverlay (
            toEngineRect (clearOverlay.cardRect()), s);
        clearCancelBtn.setBounds (toJuceRect (card.cancel));
        clearConfirmBtn.setBounds (toJuceRect (card.confirm));
    }

#if GUERRERO_INTEGRATION
    // Keep the Guerrero dialog fitted to the app when the window is resized.
    if (guerreroOverlay != nullptr)
        guerreroOverlay->setBounds (shellArea);
#endif

#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // Lab layout fix: resizing while the lab workspace is active re-runs the
    // Performance layout, which raises its 3-dot overflow buttons to the
    // front. While the lab is showing they must not surface above it;
    // returning to Performance runs the layout again and restores them.
    if (activeWorkspace == Workspace::lab)
        hideHostOverflowForLab();
#endif
}
