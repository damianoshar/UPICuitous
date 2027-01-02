#include "ExactValue.h"
#include "MainComponent.h"
#include "ArcGeometry.h"
#include "UpicButtonIcons.h"  // U11: the pass that names every control
#include "ControlTheme.h"   // R5.23: the controls' look, at an edge of its own
#include "TextTheme.h"      // R5.24: the app's text, at an edge of its own
#include "TypeTheme.h"      // R5.26: the app's typography, at an edge of its own
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
#include "LabWorkspace.h"
#include "RecentDocuments.h"
#endif
#include <algorithm>
#include <cmath>
#include <fstream>
#include <sstream>
#include <iterator>

//==============================================================================
// The component itself: the constructor, the transport and the toolbar, the
// timer and the page transformations.
//
// The controls of the material tabs live in MainComponentControls.cpp, the
// layout in MainComponentLayout.cpp, the model in MainComponentModel.cpp, the
// audio in MainComponentAudio.cpp, the MIDI in MainComponentMidi.cpp and the
// files in MainComponentFiles.cpp.

// Keep every numeric slider in the same visual family as Master Volume.
// Deliberately do not change range, behaviour, format or text-box dimensions.
namespace
{
void applyMasterVolumeSliderTheme (juce::Slider& s)
{
    const auto& look = upic::control_theme::look().slider;
    s.setColour (juce::Slider::backgroundColourId,     juce::Colour (look.background));
    s.setColour (juce::Slider::trackColourId,          juce::Colour (look.track));
    s.setColour (juce::Slider::thumbColourId,          juce::Colour (look.thumb));
    s.setColour (juce::Slider::textBoxTextColourId,    juce::Colour (look.text));
    s.setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (look.outline));
}

class PmMatrixEditor final : public juce::Component
{
    using Matrix = upic::phase_modulation::Matrix;
    static constexpr int operators = (int) upic::phase_modulation::kMatrixOperators;
    static constexpr int columns = operators + 2;
    static constexpr int columnWidth = 56;
    static constexpr int rowHeight = 28;
    static constexpr int labelWidth = 58;
    static constexpr int margin = 12;

public:
    PmMatrixEditor (const Matrix& matrix, std::function<void (Matrix)> apply)
    {
        for (int column = 0; column < columns; ++column)
        {
            auto& label = headers[(size_t) column];
            label.setText (column < operators ? "To " + juce::String (column)
                                             : (column == operators ? "Output" : "Ratio"),
                           juce::dontSendNotification);
            label.setJustificationType (juce::Justification::centred);
            addAndMakeVisible (label);
        }
        for (int row = 0; row < operators; ++row)
        {
            const auto index = (size_t) row;
            sources[index].setText ("From " + juce::String (row), juce::dontSendNotification);
            addAndMakeVisible (sources[index]);
            for (int column = 0; column < columns; ++column)
            {
                auto& cell = cells[index][(size_t) column];
                const bool ratio = column == operators + 1;
                const bool output = column == operators;
                const auto label = headers[(size_t) column].getText();
                cell.setTitle (sources[index].getText() + ", " + label);
                cell.setSliderStyle (juce::Slider::LinearBar);
                cell.setRange (ratio ? upic::phase_modulation::kRatioMin : 0.0,
                               ratio ? upic::phase_modulation::kRatioMax
                                     : output ? 1.0 : upic::phase_modulation::kIndexMax);
                cell.setNumDecimalPlacesToDisplay (3);
                cell.setValue (ratio ? matrix.ratio[index] : output ? matrix.output[index]
                                                                  : matrix.depth[index][(size_t) column]);
                applyMasterVolumeSliderTheme (cell);
                addAndMakeVisible (cell);
            }
        }
        addAndMakeVisible (applyButton);
        addAndMakeVisible (cancelButton);
        applyButton.onClick = [this, applyMatrix = std::move (apply)]
        {
            Matrix result;
            for (size_t row = 0; row < cells.size(); ++row)
            {
                for (size_t column = 0; column < result.depth[row].size(); ++column)
                    result.depth[row][column] = (float) cells[row][column].getValue();
                result.output[row] = (float) cells[row][operators].getValue();
                result.ratio[row] = (float) cells[row][operators + 1].getValue();
            }
            applyMatrix (result);
            close();
        };
        cancelButton.onClick = [this] { close(); };
        setSize (2 * margin + labelWidth + columns * columnWidth,
                 2 * margin + (operators + 2) * rowHeight);
    }

    void resized() override
    {
        auto area = getLocalBounds().reduced (margin);
        auto header = area.removeFromTop (rowHeight);
        header.removeFromLeft (labelWidth);
        for (auto& label : headers)
            label.setBounds (header.removeFromLeft (columnWidth));
        for (size_t row = 0; row < cells.size(); ++row)
        {
            auto line = area.removeFromTop (rowHeight);
            sources[row].setBounds (line.removeFromLeft (labelWidth));
            for (auto& cell : cells[row])
                cell.setBounds (line.removeFromLeft (columnWidth).reduced (2));
        }
        applyButton.setBounds (area.removeFromRight (84).reduced (2));
        cancelButton.setBounds (area.removeFromRight (84).reduced (2));
    }

private:
    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>())
            dialog->exitModalState (0);
    }

    std::array<juce::Label, columns> headers;
    std::array<juce::Label, operators> sources;
    std::array<std::array<juce::Slider, columns>, operators> cells;
    juce::TextButton applyButton { "Apply" }, cancelButton { "Cancel" };
};

class OperatorEnvelopeEditor final : public juce::Component
{
public:
    using Curve = std::vector<upic::Arc::PmPoint>;
    OperatorEnvelopeEditor (Curve points, std::function<void (Curve)> commit)
    {
        if (! points.empty())
        {
            bank.front().points.clear();
            for (auto pt : points) bank.front().points.push_back ({pt.x, pt.y});
        }
        editor.bind (&bank, &selected);
        addAndMakeVisible (editor);
        addAndMakeVisible (apply);
        addAndMakeVisible (cancel);
        apply.onClick = [this, commit]
        {
            Curve curve;
            for (const auto& pt : bank.front().points) curve.push_back ({pt.x, pt.y});
            commit (std::move (curve));
            close();
        };
        cancel.onClick = [this] { close(); };
        setSize (460, 258);
    }
    void resized() override
    {
        auto area = getLocalBounds().reduced (10);
        auto buttons = area.removeFromBottom (32);
        apply.setBounds (buttons.removeFromRight (84).reduced (2));
        cancel.setBounds (buttons.removeFromRight (84).reduced (2));
        editor.setBounds (area);
    }
private:
    void close()
    {
        if (auto* dialog = findParentComponentOfClass<juce::DialogWindow>()) dialog->exitModalState (0);
    }
    std::vector<upic::Envelope> bank {upic::Envelope {}};
    int selected = 0;
    EnvelopeEditor editor;
    juce::TextButton apply {"Apply"}, cancel {"Cancel"};
};
}

//==============================================================================
MainComponent::MainComponent(bool pluginMode)
    // v1.30 (5.3 refactor): the OSC receiver needs this component as its
    // listener, so it is constructed here rather than in place.
    : osc (*this), pluginMode_ (pluginMode)
{
    waveforms = upic::defaultWaveforms();
    envelopes = upic::defaultEnvelopes();
    ampTables = upic::defaultAmplitudeTables();   // WP2: the identity table
    pages.push_back(upic::demoPage());
    // P0.1f: the first page gets an identity of its own, so the page is the
    // same page wherever it is looked at (a later page, a saved piece, the
    // document bridge).
    pages.back().id = 1;
    for (int i = 0; i < upic::kMaxSampleSlots; ++i)
    {
        upic::SampleSlot s;
        s.id = i + 1;
        sampleSlots.push_back(std::move(s));
    }

    // R3.2: the document session's two doors. The history takes a snapshot
    // of the piece and puts it back; the restore goes through the normal
    // loader, so an undone piece gets the same checks and the same limits
    // as a loaded one - and the selection and the transport are put back
    // with it.
    document.setDocumentSource (
        [this] { return capturePieceModel(); },
        [this] (const upic::PieceModel& model) { return restorePieceModel (model); });

    // v1.33.3: the app's own LookAndFeel - the toolbar's fonts follow the
    // layout's scale, so a control's text is never wrapped or cut off.
    setLookAndFeel (&appLaf);

    // P1: the shell itself can hold the keyboard focus, so Escape can leave
    // a focus view when no control below it wants the key.
    setWantsKeyboardFocus (true);

    // v1.33.4 (M28): the job runner reports through the status line (the
    // flash message) - the runner itself is in JobRunner.h.
    jobs.announce = [this] (const juce::String& m) { flash (m); };

    // v1.18 (wave 15): publish the first model snapshot before the audio
    // device starts, so the audio thread always has a model to render from
    // (it never takes dataLock any more).
    publishModelSnapshot();

    // R7.2: the stand-alone audio host owns the device; it is the device's
    // callback and drives this component as its audio source. The plugin
    // drives the same source itself, through its own session.
    standaloneAudioHost = std::make_unique<upic::StandaloneAudioHost> (*this);

    // UPIC-278: the device choices are restored before the device opens, so
    // the saved device is the one that opens - not the default one first and
    // the saved one afterwards.
    loadDeviceChoice();

    // P11: the saved theme is restored before the controls are built, so
    // every control is constructed with the active theme's values; the
    // modern theme is the default when nothing is saved.
    loadThemeChoice();

    if (! pluginMode_)
        openStandaloneAudio (0, 2); // the VST3 wrapper gets its audio from the host
    startTimerHz(30);


    // v1.30 (5.3 refactor): the constructor is split into one method per
    //     group of controls, so each group can be read (and changed)
    //     on its own. The order is the order they appear in the window.
    buildTransportControls();
    buildViewToggles();
    buildCollapseControls();
    buildBandOverflowControls();
    buildAudioOverlay();
    buildSettingsOverlay();
    buildClearOverlay();
    buildToolOptionsPopup();
    buildWaveToolsPopup();
    buildEnvToolsPopup();
    // P2/H9: the Guerrero workbench is an in-app overlay like the others, so
    // it must be a child before setVisible can show it.
#if GUERRERO_INTEGRATION
    addChildComponent (guerreroWorkbench);
    addChildComponent (workbenchSplitter);
    workbenchSplitter.onDragStart = [this]
    {
        workbenchDragStartWidth = workbenchSidebarWidth();
    };
    workbenchSplitter.onDragDelta = [this] (int deltaX)
    {
        if (workbenchDragStartWidth <= 0)
            return;
        workbenchSidebarWidthSetting = juce::jlimit (
            upic::ui_metrics::surfaces::workbenchSidebarMinWidth,
            upic::ui_metrics::surfaces::workbenchSidebarMaxWidth,
            workbenchDragStartWidth - deltaX);
        resized();
        saveSessionSettings();
    };
    workbenchSplitter.onReset = [this]
    {
        workbenchSidebarWidthSetting = 0;
        resized();
        saveSessionSettings();
    };
    addChildComponent (generatorSidebar);
    addChildComponent (generatorSplitter);
    generatorSidebar.onChanged = [this] { refreshGeneratorPreview(); };
    generatorSidebar.onApply = [this] { applyGeneratorSidebar(); };
    generatorSidebar.onClear = [this]
    {
        generatorPreviewArcs.clear();
        generatorPreviewError.clear();
        score.setGeneratorPreviewArcs ({});
        generatorSidebar.setPreviewStatus ("Preview cleared");
    };
    generatorSidebar.onHide = [this] { closeGeneratorSidebar(); };
    generatorSplitter.onDragStart = [this]
    {
        generatorDragStartWidth = generatorSidebarWidth();
    };
    generatorSplitter.onDragDelta = [this] (int deltaX)
    {
        if (generatorDragStartWidth <= 0)
            return;
        generatorSidebarWidthSetting = juce::jlimit (
            upic::ui_metrics::surfaces::generatorSidebarMinWidth,
            upic::ui_metrics::surfaces::generatorSidebarMaxWidth,
            generatorDragStartWidth - deltaX);
        resized();
        saveSessionSettings();
    };
    generatorSplitter.onReset = [this]
    {
        generatorSidebarWidthSetting = 0;
        resized();
        saveSessionSettings();
    };
#endif
    buildLiveControls();
    buildCombos();
    buildToolbarControls();
    buildMaterialControls();
    buildSieveControls();
    buildToolsControls();
    buildStepControls();
    buildFrequencyControls();
    buildArcListPanel();
    buildMidiControls();
    buildMaterialTabs();
    buildPmControls();
    buildAdditiveControls();   // U9g: the Bank tab's card
    buildSampleControls();
    buildLiveInputControls();
    buildScoreArea();
    buildEditors();
    // P5: the hints drawer is the last child, so it is drawn over the
    // canvas and the editors when it is open. A tap on its backdrop (or
    // Escape) closes it - the Hints toggle follows.
    hintsDrawer.setName ("hintsDrawer");
    hintsDrawer.setWantsKeyboardFocus (true);
    hintsDrawer.onDismiss = [this]{
        showHints = false;
        hintsTog.setToggleState (false, juce::dontSendNotification);
        applyCanvasLayers();
        resized();
    };
    addChildComponent (hintsDrawer);   // the last child: it is drawn on top
    hintsDrawer.setVisible (false);
    // Theme all slider groups after their builders run. Previously Scrub,
    // Drag smooth, Sample grain and Live grain retained the transparent
    // JUCE value boxes instead of the Master Volume treatment.
    // F11: the toolbar's amounts are knobs now, but the palette is the
    // slider's own - the knob draws with the same colours.
    const std::vector<juce::Slider*> themedSliders = {
        &durSlider, &masterSlider, &intenSlider,
        &refSlider, &tempoSlider, &pmRatioSlider,
        &pmIndexSlider, &pmFeedbackSlider,
        &addCountSlider, &addBaseSlider, &addRolloffSlider,
        &stickSlider,
        &inGainSlider, &scrubLenSlider, &scrubCrossSlider,
        &scrubTailSlider, &scrubGrainSlider, &grainSlider,
        &dragSmoothSlider, &liveGrainSlider, &oscPortSlider,
        &oscMcPortSlider, &modRateSlider, &modDepthSlider,
        &stepDivSlider, &warpSlider, &levelSlider, &arcModSlider,
        &pitchGrainKnob, &ampGrainKnob,
        &toolOptionsPopup.cyclesSlider, &toolOptionsPopup.phaseSlider,
        &toolOptionsPopup.seedSlider, &toolOptionsPopup.walkStepSlider,
        &toolOptionsPopup.axisTimeSlider, &toolOptionsPopup.axisPitchSlider,
        &toolOptionsPopup.stampSpacingSlider, &toolOptionsPopup.stampMaxCopiesSlider,
        &waveToolsPopup.seedSlider, &waveToolsPopup.countSlider,
        &envToolsPopup.rateSlider, &envToolsPopup.scaleTimeSlider,
        &envToolsPopup.scaleAmpSlider };
    for (auto* slider : themedSliders)
        applyMasterVolumeSliderTheme (*slider);
    groupPanel.themeSliders();   // WP3
    perfView.themeSliders();     // WP8
    // WP6.4: the mixer slider is themed when the panel is lazily built (see showChannelPanel).
    // Icon-only controls remain discoverable with mouse/pen hover. Preserve
    // any more specific tooltips that the individual controls already set.
    pageAddBtn.setTooltip ("Add a page");
    pageDupBtn.setTooltip ("Duplicate the current page");
    pageDelBtn.setTooltip ("Delete the current page");
    for (auto* b : { &playBtn, &stopBtn, &menuBtn, &settingsBtn, &clearBtn,
                     &saveBtn, &loadBtn, &exportBtn, &stemsBtn, &audioBtn,
                     &waveTog, &envTog, &hintsTog, &arcListBtn,
                     &matOscTog, &matSampleTog, &matLiveTog, &matPmTog, &matBankTog,
                     &assignBtn, &delArcBtn, &muteArcBtn,
                     &loadSampleBtn, &pmImportBtn, &pmExportBtn,
                     &normMatBtn, &fadeMatBtn, &resetMatBtn,
                     &liveRevBtn, &revBtn, &waveFromSlotBtn, &sampleExtractBtn })
        if (b->getTooltip().isEmpty()) b->setTooltip (b->getButtonText());
    refreshBoxes();
    refreshScoreBinding();
    updateStatus();
    // F5: the session's fold levels and view toggles, before the first
    // layout pass (the app persists them; the selftest does not).
    loadSessionSettings();
    setSize(1280, 800);
#if GUERRERO_INTEGRATION
    // W6: restore the guarded working-document snapshot before the workbench's
    // remembered open state is applied, so a reopen lands on the same piece.
    restoreGuerreroDocumentAutosave();
    // W6: restore the workbench sidebar's open state after the initial size
    // is known, so the narrow-window sheet policy applies on the first frame.
    if (workbenchSidebarOpen)
        showGuerreroWorkbench();
    // W7: restore the Performance generator sidebar's open state/width too.
    // The two right-hand sidebars share the dock, so the workbench wins if a
    // stale session somehow remembered both.
    else if (generatorSidebarOpen)
        showGeneratorSidebar();
#endif

    // U11: give every control a name a screen reader can say. The workshops
    // the original system was built for included blind children, who were told
    // what was under their hands (Médigue :122; Simon-2020 :5-10); this shell
    // had never touched the accessibility API, so a reader found a window of
    // anonymous sliders, combos and icon buttons. One pass after the builders
    // run names each control with the wording it already carries - its own
    // text, the first line of its tooltip, or its id read as words. The canvas
    // is not a control, so it is named by hand: what it holds, and what is
    // under the pointer, is said by ScoreEditor's own handler.
    upic::a11y::nameEverything (*this);
    score.setTitle ("Score page");
    score.setDescription ("The time and pitch drawing. Move the pointer over a "
                          "line to hear when it sounds and where it goes.");
}

void MainComponent::buildTransportControls()
{
    // --- transport buttons ---
    addAndMakeVisible(playBtn); addAndMakeVisible(stopBtn); addAndMakeVisible(loopBtn); addAndMakeVisible(menuBtn);
    addAndMakeVisible(seqBtn); addAndMakeVisible(pressBtn); addAndMakeVisible(scrubBtn); addAndMakeVisible(revPlayBtn);
    addAndMakeVisible(saveBtn); addAndMakeVisible(loadBtn); addAndMakeVisible(exportBtn);
    addAndMakeVisible(stemsBtn);
    addAndMakeVisible(audioBtn); addAndMakeVisible(clearBtn);
    addAndMakeVisible(settingsBtn);
    settingsBtn.setName("settingsBtn");
    clearBtn.setName("clearBtn");
    // M37: Undo/Redo, Cut/Copy/Paste and the moved Settings/Clear buttons
    // live on the main button row.
    for (auto* b : { &undoBtn, &redoBtn, &cutBtn, &copyBtn, &pasteBtn })
        addAndMakeVisible (*b);
    undoBtn.setName ("undoBtn"); redoBtn.setName ("redoBtn");
    cutBtn.setName ("cutBtn"); copyBtn.setName ("copyBtn"); pasteBtn.setName ("pasteBtn");
    undoBtn.setTooltip ("Undo the last edit");
    redoBtn.setTooltip ("Redo the last undone edit");
    cutBtn.setTooltip ("Cut the selected arcs to the arc clipboard");
    copyBtn.setTooltip ("Copy the selected arcs to the arc clipboard");
    pasteBtn.setTooltip ("Paste the arc clipboard onto the current page");
    undoBtn.onClick = [this]
    {
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
        if (isLabWorkspaceActive()) undoGuerreroDocument();
        else
#endif
            undo();
        updateUndoRedoButtons();
    };
    redoBtn.onClick = [this]
    {
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
        if (isLabWorkspaceActive()) redoGuerreroDocument();
        else
#endif
            redo();
        updateUndoRedoButtons();
    };
    cutBtn.onClick   = [this] { cutSelectedArcs(); };
    copyBtn.onClick  = [this] { copySelectedArcs(); };
    pasteBtn.onClick = [this] { pasteArcs(); };
    updateUndoRedoButtons();

#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // Phase 3: the Performance | Lab workspace switch. The lab workspace is
    // created on first entry and reused; Performance is the host shell.
    for (auto* b : { &workspacePerfBtn, &workspaceLabBtn })
    {
        b->setClickingTogglesState (false);
        b->setColour (juce::TextButton::buttonColourId,
                      juce::Colour (upic::control_theme::look().buttonFace));
        b->setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4a6a));
        upic::buttonIcons::declareRole (*b, upic::ui_metrics::control_roles::tab);
        addAndMakeVisible (*b);
    }
    workspacePerfBtn.setName ("workspacePerfBtn");
    workspaceLabBtn.setName ("workspaceLabBtn");
    workspacePerfBtn.setTooltip ("Show the Performance workspace (the score, editors and panels)");
    workspaceLabBtn.setTooltip ("Show the composition laboratory over the shared Guerrero document");
    workspacePerfBtn.onClick = [this]{ showPerformanceWorkspace(); };
    workspaceLabBtn.onClick = [this]{ showLabWorkspace(); };
    workspacePerfBtn.setToggleState (true, juce::dontSendNotification);
#endif

    // F5 (2026-11-17): the permanent strip's Restore button. The strip keeps
    // Menu, Play/Stop, the tool selector and this button reachable at every
    // fold level, so a hidden group is never lost.
    addAndMakeVisible (restoreGroupsBtn);
    restoreGroupsBtn.setName ("restoreGroupsBtn");
    restoreGroupsBtn.setTooltip ("Expand every toolbar group again and bring back "
                                 "the envelope and waveform panels");
    restoreGroupsBtn.onClick = [this]{ restoreAllGroups(); };
    loopBtn.setName("loopBtn");
    seqBtn.setName("seqBtn");
    revPlayBtn.setName("revPlayBtn");
    pressBtn.setName("pressBtn");
    scrubBtn.setName("scrubBtn");

    // --- P6: the on/off grammar -------------------------------------------
    // The role says which indicator a control plays; the caption never
    // does. The transport's toggles are modes (they wear the coloured
    // icon plate), the settings' toggles are parameter switches (they wear
    // the tick box), and each one says what its state does.
    upic::buttonIcons::declareToggleRole (loopBtn,
        upic::ui_metrics::control_roles::modeToggle,
        "the page loops", "the page plays once");
    upic::buttonIcons::declareToggleRole (seqBtn,
        upic::ui_metrics::control_roles::modeToggle,
        "the pages are sequenced", "the pages are played in order");
    upic::buttonIcons::declareToggleRole (revPlayBtn,
        upic::ui_metrics::control_roles::modeToggle,
        "the page plays backwards", "the page plays forwards");
    upic::buttonIcons::declareToggleRole (pressBtn,
        upic::ui_metrics::control_roles::modeToggle,
        "the pressure is recorded", "the pressure is ignored");
    upic::buttonIcons::declareToggleRole (scrubBtn,
        upic::ui_metrics::control_roles::modeToggle,
        "the score is auditioned while you scrub it",
        "the score is silent while you scrub it");
    upic::buttonIcons::declareToggleRole (snapBtn,
        upic::ui_metrics::control_roles::parameterSwitch,
        "the selection snaps to the grid", "the selection moves freely");
    upic::buttonIcons::declareToggleRole (snapToGeoBtn,
        upic::ui_metrics::control_roles::parameterSwitch,
        "drawing snaps to nearby geometry", "drawing uses the grid only");
    snapToGeoBtn.setName ("snapToGeoBtn");
    snapToGeoBtn.setTooltip ("Snap drawing to arc points, guide lines, the playhead, zone borders and page edges.");
    snapToGeoBtn.setColour (juce::ToggleButton::tickColourId,
                            juce::Colour (upic::text_theme::look().accent));

    if (pluginMode_) audioBtn.setVisible(false);
    saveBtn.setVisible (false); loadBtn.setVisible (false); exportBtn.setVisible (false); stemsBtn.setVisible (false); audioBtn.setVisible (false);
    loopBtn.setToggleState(true, juce::dontSendNotification);
    snapBtn.setToggleState(true, juce::dontSendNotification);
    snapToGeoBtn.setToggleState (false, juce::dontSendNotification);
    addAndMakeVisible(snapBtn);
    addAndMakeVisible (snapToGeoBtn);
    intensityDisplayBtn.setName ("intensityDisplayBtn");
    intensityDisplayBtn.setTooltip ("Show point intensity in the width and opacity of the score's arcs.");
    upic::buttonIcons::declareToggleRole (intensityDisplayBtn, upic::ui_metrics::control_roles::parameterSwitch,
        "arc strokes show point intensity", "arc strokes use a constant width");
    liveAuditionBtn.setName ("liveAuditionBtn");
    liveAuditionBtn.setTooltip ("Hear the pointer's pitch while drawing or dragging a point in the standalone app. "
                                "With a pen, hovering an arc holds that arc's own note at that moment - the transport "
                                "does not move.");
    upic::buttonIcons::declareToggleRole (liveAuditionBtn, upic::ui_metrics::control_roles::parameterSwitch,
        "drawing and point dragging play a preview tone", "drawing and point dragging are silent");
    for (auto* button : { &intensityDisplayBtn, &liveAuditionBtn })
    {
        button->setColour (juce::ToggleButton::tickColourId, juce::Colour (upic::text_theme::look().accent));
        button->onClick = [this] { applyDrawingFeedback(); };
        addAndMakeVisible (*button);
    }
    liveAuditionBtn.setEnabled (! pluginMode_);
    // U8: the band is on until it is declined, because the piece's length is
    // not in the toolbar, the status line or the sheet - seeing it is the only
    // way to know it. Declining costs nothing but the band itself.
    pieceBandBtn.setName ("pieceBandBtn");
    pieceBandBtn.setTooltip ("Show the piece's whole length as a band above the workspace's "
                             "canvases: one band per page, the joins marked, and the moment "
                             "placed by the piece. Read only - it takes thirty-four units of "
                             "canvas and changes no page.");
    upic::buttonIcons::declareToggleRole (pieceBandBtn, upic::ui_metrics::control_roles::parameterSwitch,
        "the piece's length band is above the canvases", "the canvases take the whole area");
    pieceBandBtn.setColour (juce::ToggleButton::tickColourId,
                            juce::Colour (upic::text_theme::look().accent));
    pieceBandBtn.setToggleState (true, juce::dontSendNotification);
    pieceBandBtn.onClick = [this] { applyBandVisibility(); };
    addAndMakeVisible (pieceBandBtn);
    // U8: the voice is the band's other cost, and it is a different person's question.
    // Declining the band was never a request for silence, and keeping the band is not a
    // request to hear every join either - so they are asked apart and both are remembered.
    pieceVoiceBtn.setName ("pieceVoiceBtn");
    pieceVoiceBtn.setTooltip ("Say each page change to a screen reader as the transport crosses "
                              "the join - 'Page 2 of 3, 8.0 seconds, from 12.0.' With this off the "
                              "band still shows the piece, its title still reads it out when asked, "
                              "and nothing else in the app goes quiet.");
    upic::buttonIcons::declareToggleRole (pieceVoiceBtn, upic::ui_metrics::control_roles::parameterSwitch,
        "page joins are announced to a screen reader", "page joins stay unspoken");
    pieceVoiceBtn.setColour (juce::ToggleButton::tickColourId,
                             juce::Colour (upic::text_theme::look().accent));
    pieceVoiceBtn.setToggleState (true, juce::dontSendNotification);
    pieceVoiceBtn.onClick = [this] { applyBandVoice(); };
    addAndMakeVisible (pieceVoiceBtn);

    playBtn.onClick = [this]{ startPlayback(); };
    playBtn.setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2a6a3a));
    playBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a8a4a));
    stopBtn.setTooltip("Stop; double-click to return to the start");
    stopBtn.setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff6a2a2a));
    // ToggleButtons have no button background in LookAndFeel_V4 - colour the
    // tick so each transport toggle still reads as a coloured control.
    loopBtn.setColour (juce::ToggleButton::tickColourId,    juce::Colour (0xff4a7ac8));
    seqBtn.setColour  (juce::ToggleButton::tickColourId,    juce::Colour (0xff4a7ac8));
    revPlayBtn.setColour (juce::ToggleButton::tickColourId, juce::Colour (0xffc07830));
    pressBtn.setColour (juce::ToggleButton::tickColourId,   juce::Colour (0xff9a5ac8));
    scrubBtn.setColour (juce::ToggleButton::tickColourId,   juce::Colour (0xff5a9ac8));
    snapBtn.setColour (juce::ToggleButton::tickColourId,    juce::Colour (0xff3a9a5a));
    stopBtn.onClick = [this]{
        // v1.27: a double-click (or double-tap) rewinds, a single click stops.
        const double nowMs = juce::Time::getMillisecondCounterHiRes();
        const bool doubleClick = (nowMs - lastStopClickMs) <= 400.0;
        lastStopClickMs = nowMs;
        stopPlayback();
        if (doubleClick)
        {
            seekPlayhead(0.0);
            score.repaint();
        }
    };
    // v1.33.4 (M22): the loop and the page sequencer are part of the model
    // the audio thread renders from, so they have to mark it as changed -
    // the status timer publishes the snapshot only when the revision moved.
    loopBtn.onClick = [this]{ loopPage = loopBtn.getToggleState(); markModelChanged (false); };
    seqBtn.onClick = [this]{ runEdit ("Sequence the pages", [this]{
        seqPages = seqBtn.getToggleState();
        markModelChanged();
    }); };
    revPlayBtn.onClick = [this]{
        const bool rev = revPlayBtn.getToggleState();
        const double now = playRate.load(std::memory_order_relaxed);
        const double nxt = rev ? -1.0 : 1.0;
        if (! upic::exactlyEqual (nxt, now))
        {
            prevPlayRate.store(now, std::memory_order_relaxed);
            playRate.store(nxt, std::memory_order_relaxed);
            if (transportActive())
                dirChangeSerial.fetch_add(1, std::memory_order_relaxed);
        }
    };
    pressBtn.onClick = [this]{
        recordPressure = pressBtn.getToggleState();
        score.setRecordPressure(recordPressure);
    };
    scrubBtn.onClick = [this]{ scrubAudition = scrubBtn.getToggleState(); };
    scrubBtn.setToggleState(scrubAudition, juce::dontSendNotification);

    for (auto* s : { &scrubLenSlider, &scrubCrossSlider, &scrubTailSlider, &scrubGrainSlider })
    {
        // F11: the knob draws its own value (and takes a typed value on a
        // double click), so it has no text box.
        s->setNumDecimalPlacesToDisplay(0);
        addAndMakeVisible(s);
    }
    scrubLenSlider.setName ("scrubLenSlider");
    scrubCrossSlider.setName ("scrubCrossSlider");
    scrubGrainSlider.setName ("scrubGrainSlider");
    for (auto* l : { &scrubLenLab, &scrubCrossLab, &scrubTailLab, &scrubGrainLab })
    {
        l->setJustificationType(juce::Justification::centredRight);
        l->setFont (upic::type_theme::font (upic::type_theme::look().section));
        l->setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().strong));
        // the label is plain text on the toolbar card (the reference's
        // labels carry no plate of their own)
        l->setColour(juce::Label::backgroundColourId, juce::Colour(upic::text_theme::look().labelBackground));
        addAndMakeVisible(l);
    }
    scrubLenSlider.setTextValueSuffix(" ms");
    scrubCrossSlider.setTextValueSuffix(" ms");
    scrubTailSlider.setTextValueSuffix(" ms");
    scrubLenSlider.setRange(20.0, 1000.0, 1.0);
    scrubLenSlider.setValue(scrubPreviewLen.load (std::memory_order_relaxed) * 1000.0
                                / audioSampleRate(),
                            juce::dontSendNotification);
    scrubLenSlider.onValueChange = [this]{
        scrubPreviewLen.store (
            juce::jmax (64, (int) (audioSampleRate() * scrubLenSlider.getValue() / 1000.0)),
            std::memory_order_relaxed);
    };
    scrubCrossSlider.setRange(0.0, 1000.0, 1.0);
    scrubCrossSlider.setValue((double) scrubCrossMs, juce::dontSendNotification);
    scrubCrossSlider.onValueChange = [this]{ scrubCrossMs = (int) scrubCrossSlider.getValue(); };
    scrubTailSlider.setRange(0.0, 1000.0, 1.0);
    // v1.33.4 (L14): the tail length is written here (the message thread)
    // and read by the audio thread (the freeze fade) - it is atomic.
    scrubTailSlider.setName ("scrubTailSlider");
    scrubTailSlider.setValue((double) scrubTailMs.load (std::memory_order_relaxed), juce::dontSendNotification);
    scrubTailSlider.onValueChange = [this]{ scrubTailMs.store ((int) scrubTailSlider.getValue(), std::memory_order_relaxed); };
    scrubGrainSlider.setTextValueSuffix(" ms");
    scrubGrainSlider.setRange(5.0, 500.0, 1.0);
    scrubGrainSlider.setValue((double) scrubGrainMs, juce::dontSendNotification);
    scrubGrainSlider.onValueChange = [this]{
        scrubGrainMs = (int) scrubGrainSlider.getValue();
        engine.setScrubGrainMs(scrubGrainMs);
        scrubEngine.setScrubGrainMs(scrubGrainMs);
    };
    engine.setScrubGrainMs(scrubGrainMs);
    scrubEngine.setScrubGrainMs(scrubGrainMs);

    grainLab.setJustificationType(juce::Justification::centredRight);
    grainLab.setFont (upic::type_theme::font (upic::type_theme::look().section));
    grainLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().strong));
    grainLab.setColour(juce::Label::backgroundColourId, juce::Colour(upic::text_theme::look().labelBackground));
    addAndMakeVisible(grainLab);
    grainSlider.setNumDecimalPlacesToDisplay(0);
    grainSlider.setName ("grainSlider");
    grainSlider.setTextValueSuffix(" ms");
    grainSlider.setRange (upic::live_input::kGrainMinMs, upic::live_input::kGrainMaxMs,
                          upic::live_input::kGrainIntervalMs);
    grainSlider.setValue((double) sampleGrainMs, juce::dontSendNotification);
    grainSlider.onValueChange = [this]{
        sampleGrainMs = (int) grainSlider.getValue();
        engine.setSampleGrainMs(sampleGrainMs);
        scrubEngine.setSampleGrainMs(sampleGrainMs);
    };
    addAndMakeVisible(grainSlider);
    engine.setSampleGrainMs(sampleGrainMs);
    scrubEngine.setSampleGrainMs(sampleGrainMs);
    muteDragBtn.setClickingTogglesState(true);
    muteDragBtn.setName("muteDragBtn");
    upic::buttonIcons::declareToggleRole (muteDragBtn,
        upic::ui_metrics::control_roles::modeToggle,
        "the voice is muted while you drag it",
        "the voice sounds while you drag it");
    muteDragBtn.setToggleState(muteWhileDragging.load(), juce::dontSendNotification);
    muteDragBtn.onClick = [this]{ muteWhileDragging.store(muteDragBtn.getToggleState(), std::memory_order_relaxed); };
    muteDragBtn.setColour(juce::ToggleButton::tickColourId, juce::Colour(0xff9a5ac8));
    addAndMakeVisible(muteDragBtn);
    dragSmoothLab.setJustificationType(juce::Justification::centredRight);
    dragSmoothLab.setFont (upic::type_theme::font (upic::type_theme::look().section));
    dragSmoothLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().strong));
    dragSmoothLab.setColour(juce::Label::backgroundColourId, juce::Colour(upic::text_theme::look().labelBackground));
    addAndMakeVisible(dragSmoothLab);
    dragSmoothSlider.setNumDecimalPlacesToDisplay(0);
    dragSmoothSlider.setName ("dragSmoothSlider");
    dragSmoothSlider.setTextValueSuffix(" ms");
    dragSmoothSlider.setRange(0.0, 1000.0, 1.0);
    dragSmoothSlider.setValue((double) dragSmoothMs.load(), juce::dontSendNotification);
    dragSmoothSlider.onValueChange = [this]{ dragSmoothMs.store((int) dragSmoothSlider.getValue(), std::memory_order_relaxed); };
    addAndMakeVisible(dragSmoothSlider);
    stemsBtn.onClick = [this]{ exportStems(); };
    snapBtn.onClick = [this]{ score.setSnap(snapBtn.getToggleState()); };
    snapToGeoBtn.onClick = [this]{ setSnapToGeometryUi (snapToGeoBtn.getToggleState()); };
}

void MainComponent::buildViewToggles()
{
    // v1.7: view toggles — hide the waveform/envelope editors at the bottom
    // and the instruction hints, so the canvas gains the space. View state
    // only: nothing here changes the piece.
    for (auto* t : { &waveTog, &envTog, &hintsTog })
    {
        t->setClickingTogglesState(true);
        t->setToggleState(true, juce::dontSendNotification);
        t->setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff3a4a6a));
        // P6: the strip's buttons are tabs - the filled segmented button
        // is their appearance, and the role says so.
        upic::buttonIcons::declareRole (*t,
            upic::ui_metrics::control_roles::tab);
        addAndMakeVisible(t);
    }
    waveTog.setTooltip("Show/hide the waveform editor");
    envTog.setTooltip("Show/hide the envelope editor");
    hintsTog.setTooltip("Show/hide the instruction hints");
    waveTog.onClick  = [this]{
        showWaveEd = waveTog.getToggleState();
        resized();
    };
    envTog.onClick   = [this]{
        showEnvEd = envTog.getToggleState();
        resized();
    };
    hintsTog.onClick = [this]{
        showHints = hintsTog.getToggleState();
        applyCanvasLayers();
        resized();
    };

    // The waveform and envelope preset rows keep their own 3-dot when a
    // preset does not fit: the buttons themselves are never squeezed.
    struct PresetOverflow
    {
        juce::TextButton* button;
        const char* name;
        const char* title;
        const std::vector<juce::Component*>* hidden;
    };
    for (const auto& po : { PresetOverflow { &wavePresetOverflowBtn, "waveOverflowBtn",
                                             "Waveform presets options", &waveHiddenPresets },
                            PresetOverflow { &envPresetOverflowBtn, "envOverflowBtn",
                                             "Envelope presets options", &envHiddenPresets } })
    {
        auto& b = *po.button;
        b.setName (po.name);
        b.setTitle (po.title);
        b.setTooltip ("Show the presets that do not fit this window");
        b.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4a6a));
        upic::buttonIcons::declareRole (b, upic::ui_metrics::control_roles::tab);
        auto* hidden = po.hidden;
        b.onClick = [this, &b, hidden]{ showEditorOverflowMenu (b, *hidden); };
        addChildComponent (b);
        b.setVisible (false);
    }

    // The tab strip's own 3-dot (snap mode): Arcs, Workspace, Wave, Env,
    // Hints (and any material tab) that do not fit move there instead of
    // disappearing.
    tabOverflowBtn.setName ("tabOverflowBtn");
    tabOverflowBtn.setTitle ("Tab strip options");
    tabOverflowBtn.setTooltip ("Show the tabs and view toggles that do not fit this window");
    tabOverflowBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4a6a));
    upic::buttonIcons::declareRole (tabOverflowBtn, upic::ui_metrics::control_roles::tab);
    tabOverflowBtn.onClick = [this]{ showTabOverflowMenu(); };
    addChildComponent (tabOverflowBtn);
    tabOverflowBtn.setVisible (false);

    // WP9: the workspace toggle. It opens the multi-page workspace: two to
    // four pages side by side, each on its own canvas, all of them on the
    // app's one transport.
    workspaceBtn.setName ("workspaceBtn");
    workspaceBtn.setClickingTogglesState (true);
    workspaceBtn.setToggleState (false, juce::dontSendNotification);
    workspaceBtn.setTooltip ("Show the pages side by side (the workspace)");
    upic::buttonIcons::declareRole (workspaceBtn,
        upic::ui_metrics::control_roles::tab);
    addAndMakeVisible (workspaceBtn);
    workspaceBtn.onClick = [this]{ setWorkspaceOpen (workspaceBtn.getToggleState()); };

    // WP9: the divider between the first canvas and the rest. It moves the
    // split, and the split travels with the piece.
    addAndMakeVisible (workspaceSplitter);
    workspaceSplitter.setVisible (false);
    workspaceSplitter.onSplitStart = [this]{ beginEdit ("Resize the workspace"); };
    workspaceSplitter.onSplit = [this](double f){
        workspace.setSplit (f);
        markModelChanged();   // the layout is part of the piece
        resized();
    };
    workspaceSplitter.onSplitEnd = [this]{ endEdit(); };
}

void MainComponent::buildCollapseControls()
{
    // The four collapse controls. They sit in the permanent strip, so the
    // way back from a collapse is never one of the things a collapse hides.
    //
    //   Panels    closes every open tool surface and the bottom
    //             envelope/waveform editor panels; its face lights up while
    //             the panels are closed, and a press from that state brings
    //             the envelope and waveform panels back.
    //   Collapse  a toggle: folds every toolbar card (File, Transport,
    //             Sequences, ...) to its header and brings it back on a
    //             second press.
    //   Layers    a toggle: hides the canvas's guide layers.
    //   Close all the three at once.
    //
    // They are view state only: no command, no undo step, no model change.
    for (auto* b : { &closePanelsBtn, &collapseToolsBtn, &hideLayersBtn, &closeAllToolsBtn })
        addAndMakeVisible (*b);

    closePanelsBtn.setName ("closePanelsBtn");
    closePanelsBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4a6a));
    closePanelsBtn.setTooltip ("Close every open tool panel (the mixer, the tables, "
                               "the workbench, the settings, the hints and the "
                               "envelope and waveform panels); press again when the "
                               "panels are closed to bring the envelope and waveform "
                               "panels back");
    closePanelsBtn.onClick = [this]{ toggleToolPanels(); };

    collapseToolsBtn.setName ("collapseToolsBtn");
    collapseToolsBtn.setClickingTogglesState (true);
    collapseToolsBtn.setToggleState (false, juce::dontSendNotification);
    collapseToolsBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4a6a));
    upic::buttonIcons::declareRole (collapseToolsBtn,
        upic::ui_metrics::control_roles::tab);
    collapseToolsBtn.setTooltip ("Collapse the toolbar cards (File, Transport, Sequences and the rest) "
                                 "to their headers; press again to bring them back");
    collapseToolsBtn.onClick = [this]{ setToolsCollapsed (collapseToolsBtn.getToggleState()); };

    hideLayersBtn.setName ("hideLayersBtn");
    hideLayersBtn.setClickingTogglesState (true);
    hideLayersBtn.setToggleState (false, juce::dontSendNotification);
    hideLayersBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff3a4a6a));
    upic::buttonIcons::declareRole (hideLayersBtn,
        upic::ui_metrics::control_roles::tab);
    hideLayersBtn.setTooltip ("Hide the canvas's guide layers (the grid, the hints "
                              "and the sieve guides); the arcs stay");
    hideLayersBtn.onClick = [this]{ setCanvasLayersHidden (hideLayersBtn.getToggleState()); };

    closeAllToolsBtn.setName ("closeAllToolsBtn");
    closeAllToolsBtn.setTooltip ("Close every tool panel and the editors, collapse the "
                                 "toolbar cards and hide the canvas layers - all at once");
    closeAllToolsBtn.onClick = [this]{ closeAllTools(); };
}

void MainComponent::buildAudioOverlay()
{
    // v1.7 audio settings as an in-app overlay (Android has no closable
    // dialog windows). The selector is created on first use; OK or a tap
    // on the backdrop dismisses it.
    audioOverlay.setName("audioOverlay");
    audioOverlay.setVisible(false);
    audioOverlay.onDismiss = [this]{ closeAudioSettings(); };
    addChildComponent(audioOverlay); // stays hidden until the Audio button opens it
    audioOkBtn.onClick = [this]{ closeAudioSettings(); saveDeviceChoice(); };
    // P6: the primary action, and the row it is in wears the primary type
    // step - so the row never mixes the two sizes.
    upic::buttonIcons::declareRole (audioOkBtn,
        upic::ui_metrics::control_roles::primaryAction);
    upic::buttonIcons::declareActionRow ({ &audioOkBtn });
    audioOverlay.addAndMakeVisible(audioOkBtn);
}

void MainComponent::buildSettingsOverlay()
{
    // v1.30 (UPIC-54/56): MIDI and OSC get their own settings overlay; the
    // audio overlay is only the device selector now. Like the audio overlay,
    // this is in-app because Android has no closable dialog windows.
    settingsOverlay.title = "MIDI + OSC Settings";
    settingsOverlay.setName("settingsOverlay");
    settingsOverlay.setVisible(false);
    settingsOverlay.onDismiss = [this]{ closeSettings(); };
    addChildComponent(settingsOverlay);
    settingsOkBtn.setName("settingsOkBtn");
    settingsOkBtn.onClick = [this]{ closeSettings(); };
    settingsOverlay.addAndMakeVisible(settingsOkBtn);
    oscApplyBtn.setName("oscApplyBtn");
    oscApplyBtn.onClick = [this]{ applyOscSettings(); };
    settingsOverlay.addAndMakeVisible(oscApplyBtn);
    // P6: Apply is the row's primary action, so the whole row wears the
    // primary type step.
    upic::buttonIcons::declareRole (oscApplyBtn,
        upic::ui_metrics::control_roles::primaryAction);
    upic::buttonIcons::declareActionRow ({ &settingsOkBtn, &oscApplyBtn });

    midiSectionLab.setName("midiSectionLab");
    // P10: the MIDI and OSC setting headings are header surfaces.
    upic::buttonIcons::declareSurfaceRole (midiSectionLab,
        upic::ui_metrics::surface_roles::header);
    midiSectionLab.setFont (upic::type_theme::font (upic::type_theme::look().heading));
    midiSectionLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().warning));
    oscSectionLab.setName("oscSectionLab");
    upic::buttonIcons::declareSurfaceRole (oscSectionLab,
        upic::ui_metrics::surface_roles::header);
    oscSectionLab.setFont (upic::type_theme::font (upic::type_theme::look().heading));
    oscSectionLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().accent));
    settingsOverlay.addAndMakeVisible(midiSectionLab);
    settingsOverlay.addAndMakeVisible(oscSectionLab);

    oscStatusLab.setName("oscStatusLab");
    oscStatusLab.setFont (upic::type_theme::font (upic::type_theme::look().body));
    oscStatusLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().status));
    oscStatusLab.setJustificationType(juce::Justification::centredLeft);
    settingsOverlay.addAndMakeVisible(oscStatusLab);

    oscPortLab.setName("oscPortLab");
    oscPortLab.setJustificationType(juce::Justification::centredRight);
    oscPortLab.setFont (upic::type_theme::font (upic::type_theme::look().section));
    oscPortLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().strong));
    oscPortSlider.setName("oscPortSlider");
    oscPortSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    oscPortSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 18);
    oscPortSlider.setNumDecimalPlacesToDisplay(0);
    oscPortSlider.setRange(1024.0, 65535.0, 1.0);
    oscPortSlider.setValue((double) osc.getPort(), juce::dontSendNotification);
    oscPortSlider.setTooltip("UDP port for /upic/scrub messages (default 9000).");
    settingsOverlay.addAndMakeVisible(oscPortLab);
    settingsOverlay.addAndMakeVisible(oscPortSlider);

    oscMcBtn.setName("oscMcBtn");
    oscMcBtn.setTooltip("Also listen on MobMuPlat's default multicast address.");
    // P6: a parameter switch - the tick box, not an icon plate.
    upic::buttonIcons::declareToggleRole (oscMcBtn,
        upic::ui_metrics::control_roles::parameterSwitch,
        "the OSC messages also reach MobMuPlat's multicast address",
        "the OSC messages stay on this machine");
    oscMcBtn.setToggleState(osc.isMulticastEnabled(), juce::dontSendNotification);
    settingsOverlay.addAndMakeVisible(oscMcBtn);
    oscOnBtn.setName("oscOnBtn");
    upic::buttonIcons::declareToggleRole (oscOnBtn,
        upic::ui_metrics::control_roles::parameterSwitch,
        "the OSC messages are sent", "the OSC messages are not sent");
    oscOnBtn.setToggleState(osc.isEnabled(), juce::dontSendNotification);
    settingsOverlay.addAndMakeVisible(oscOnBtn);
    oscGroupLab.setName("oscGroupLab");
    oscGroupLab.setJustificationType(juce::Justification::centredRight);
    oscGroupLab.setFont (upic::type_theme::font (upic::type_theme::look().section));
    oscGroupLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().strong));
    oscGroupEdit.setName("oscGroupEdit");
    oscGroupEdit.setText(osc.getMulticastGroup(), juce::dontSendNotification);
    oscGroupEdit.setInputRestrictions(32);
    oscGroupEdit.setTooltip("Multicast group (default 224.0.0.1).");
    settingsOverlay.addAndMakeVisible(oscGroupLab);
    settingsOverlay.addAndMakeVisible(oscGroupEdit);
    oscMcPortLab.setName("oscMcPortLab");
    oscMcPortLab.setJustificationType(juce::Justification::centredRight);
    oscMcPortLab.setFont (upic::type_theme::font (upic::type_theme::look().section));
    oscMcPortLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().strong));
    oscMcPortSlider.setName("oscMcPortSlider");
    oscMcPortSlider.setSliderStyle(juce::Slider::LinearHorizontal);
    oscMcPortSlider.setTextBoxStyle(juce::Slider::TextBoxRight, false, 64, 18);
    oscMcPortSlider.setNumDecimalPlacesToDisplay(0);
    oscMcPortSlider.setRange(1024.0, 65535.0, 1.0);
    oscMcPortSlider.setValue((double) osc.getMulticastPort(), juce::dontSendNotification);
    oscMcPortSlider.setTooltip("Multicast port (default 54321).");
    settingsOverlay.addAndMakeVisible(oscMcPortLab);
    settingsOverlay.addAndMakeVisible(oscMcPortSlider);

    if (pluginMode_)
    {
        for (juce::Component* control : std::initializer_list<juce::Component*>{
                 &oscOnBtn, &oscPortSlider, &oscMcBtn, &oscGroupEdit,
                 &oscMcPortSlider, &oscApplyBtn })
            control->setEnabled (false);
    }
    updateOscStatus();
}

void MainComponent::buildClearOverlay()
{
    // v1.27: Clear is destructive, so it asks first (in-app, so it also works
    // on Android). The confirm button is red, like the Clear button itself.
    clearOverlay.setName("clearOverlay");
    clearOverlay.setWantsKeyboardFocus(true);
    clearOverlay.setVisible(false);
    clearOverlay.onCancel = [this]{ closeClearWarning(); };
    addChildComponent(clearOverlay);
    clearConfirmBtn.setName("clearConfirmBtn");
    clearCancelBtn.setName("clearCancelBtn");
    clearConfirmBtn.setColour(juce::TextButton::buttonColourId,   juce::Colour(0xff8a2a2a));
    clearConfirmBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xffaa3a3a));
    clearCancelBtn.setColour(juce::TextButton::buttonColourId,    juce::Colour(0xff3a3a46));
    clearConfirmBtn.onClick = [this]{ clearCurrentPage(); closeClearWarning(); };
    clearCancelBtn.onClick  = [this]{ closeClearWarning(); };
    // P6: the confirm is the row's primary action, so the whole row wears
    // the primary type step.
    upic::buttonIcons::declareRole (clearConfirmBtn,
        upic::ui_metrics::control_roles::primaryAction);
    upic::buttonIcons::declareActionRow ({ &clearConfirmBtn, &clearCancelBtn });
    clearOverlay.addAndMakeVisible(clearConfirmBtn);
    clearOverlay.addAndMakeVisible(clearCancelBtn);
}

void MainComponent::buildToolOptionsPopup()
{
    // D2: the Shape tool's selector and parameters. The card is an overlay
    // like the other in-app panels (Android has no closable dialog windows),
    // so a tap on the backdrop or Escape dismisses it. The opener is in the
    // Tools flow group, never in the permanent strip.
    toolOptionsPopup.setName ("toolOptionsPopup");
    toolOptionsPopup.setWantsKeyboardFocus (true);
    toolOptionsPopup.setVisible (false);
    toolOptionsPopup.onDismiss = [this]{ closeToolOptions(); };
    toolOptionsPopup.onReferenceLayers = [this]{ showReferenceLayers(); };
    toolOptionsPopup.onSettingsChanged = [this]
    {
        score.setShapeSettings (toolOptionsPopup.getSettings());
        score.setSymmetrySettings (toolOptionsPopup.getSymmetrySettings());
        score.setStampSettings (toolOptionsPopup.getStampSettings());
        setSnapToGeometryUi (toolOptionsPopup.getSnapToGeometry());
    };
    addChildComponent (toolOptionsPopup);
    toolOptionsPopup.setSettings (score.getShapeSettings());
    toolOptionsPopup.setSymmetrySettings (score.getSymmetrySettings());
    toolOptionsPopup.setStampSettings (score.getStampSettings());
    toolOptionsPopup.setSnapToGeometry (score.getSnapToGeometry());
}

void MainComponent::buildWaveToolsPopup()
{
    // D16: the wave cycle's shape tools, whole-wave commands and additive
    // partials. The card is an overlay like the other in-app panels, so a
    // tap on the backdrop or Escape dismisses it. Its opener is the compact
    // button in the waveform editor's title row.
    waveToolsPopup.setName ("waveToolsPopup");
    waveToolsPopup.setWantsKeyboardFocus (true);
    waveToolsPopup.setVisible (false);
    waveToolsPopup.onDismiss = [this]{ closeWaveTools(); };
    addChildComponent (waveToolsPopup);
}

void MainComponent::buildEnvToolsPopup()
{
    // D17: the envelope curve's generators, mirrors and whole-curve commands.
    // The card is an overlay like the other in-app panels, so a tap on the
    // backdrop or Escape dismisses it. Its opener is the compact button in
    // the envelope editor's header row.
    envToolsPopup.setName ("envToolsPopup");
    envToolsPopup.setWantsKeyboardFocus (true);
    envToolsPopup.setVisible (false);
    envToolsPopup.onDismiss = [this]{ closeEnvTools(); };
    addChildComponent (envToolsPopup);
}

void MainComponent::buildLiveControls()
{
    // v1.9: the live pitch algorithm is selectable - the v1.5 granular
    // shifter stays the default. Tape = varispeed with crossfaded re-anchors
    // (low latency, keeps transients), vocoder = FFT phase vocoder (clean on
    // sustained material). Session-only, like the rest of the audio settings.
    livePitchLab.setName("livePitchLab");
    livePitchBox.setName("livePitchBox");
    // R5.10: the live input panel's description (Source/LiveInput.h) owns the
    // words, the domains and the lists.
    namespace li = upic::live_input;
    for (auto& mode : li::pitchModes())
        livePitchBox.addItem (mode.name, li::pitchItemId (mode.mode));
    livePitchBox.setSelectedId (li::kDefaultPitchItemId, juce::dontSendNotification);
    livePitchBox.onChange = [this]{
        const int pm = li::pitchModeForItemId (livePitchBox.getSelectedId());
        runEdit ("Live pitch", [this, pm]{
            // v1.33.4 (M21): the vocoder's working memory is prepared BEFORE the
            // audio thread can see the new mode
            prepareVocodersIfNeeded (engine.getSamplePitchMode(), pm);
            engine.setLivePitchMode(pm);
            markModelChanged(); // v1.15: the live voices re-anchor -> fade across it
        });
        flash("Live pitch: " + livePitchBox.getText());
    };
    // v1.21: the live pitch algorithm moved out of the audio settings
    // overlay into the material row (the tab IS the material - the overlay
    // is for the device). The label matches the Sample tab's "Pitch": the
    // tab says which material it is.
    livePitchLab.setText("Pitch", juce::dontSendNotification);
    addAndMakeVisible(livePitchLab);
    addAndMakeVisible(livePitchBox);

    // v1.20 (wave 18): the live reverse - the microphone's last N seconds
    // played backwards. N is the buffer duration the user picks; the effect
    // is a reverse delay: every N-second segment of the input is captured
    // and then played back mirrored (the pitch is the arc's, as usual).
    // The controls live in the material row (the tab IS the material), not
    // in the audio settings overlay - that one is for the device.
    liveRevLab.setName("liveRevLab");
    liveRevLenBox.setName("liveRevLenBox");
    for (int i = 0; i < (int) li::reverseLengths().size(); ++i)
        liveRevLenBox.addItem (li::reverseLengths()[(size_t) i].name,
                               li::reverseLengthItemId (i));
    liveRevLenBox.setSelectedId (li::kDefaultReverseLengthItemId, juce::dontSendNotification);
    liveRevLenBox.onChange = [this]{
        revBufSec = li::reverseLengthForItemId (liveRevLenBox.getSelectedId());
        updateRevBuffers();
    };
    liveRevBtn.setName("liveRevBtn");
    liveRevBtn.setClickingTogglesState(true);
    liveRevBtn.onClick = [this]{
        const bool on = liveRevBtn.getToggleState();
        runEdit ("Live reverse", [this, on]{
            revLiveOn.store(on, std::memory_order_relaxed);
            {
                // v1.21: the global Rev is a bulk edit - it sets the direction on
                // every live arc (the arc list's Rev box is the per-arc control)
                juce::ScopedLock l(dataLock);
                for (auto& pg : pages)
                    for (auto& a : pg.arcs)
                        if (a.mode == 2) a.reversed = on;
                markModelChanged();
                publishModelSnapshot();
                arcListDirty = true;
            }
            if (on)
            {
                // start a fresh capture, so the first segment is not a mix of the
                // old content and the new input
                revCapIdx = 0; revPlayIdx = 1;
                revCapHead = 0; revCapCount = 0; revPlayHead = 0;
                updateRevBuffers();
            }
            markModelChanged(); // the live voices re-anchor -> fade across it
        });
        engine.resetLiveVoices();
        scrubEngine.resetLiveVoices();
        flash(on ? "Live reverse: " + juce::String (revBufSec, 1) + " s buffer"
                 : "Live reverse off");
    };
    addAndMakeVisible(livePitchLab);
    addAndMakeVisible(livePitchBox);
    addAndMakeVisible(liveRevLab);
    addAndMakeVisible(liveRevLenBox);
    addAndMakeVisible(liveRevBtn);

    // v1.30: the live granular grain size. The SAMPLE tab has had one since
    // v1.19 (grainSlider); the LIVE tab's granular shifter used a fixed
    // 40 ms hop, so this control exposes the same 5-500 ms range.
    liveGrainLab.setName("liveGrainLab");
    liveGrainLab.setJustificationType(juce::Justification::centredRight);
    liveGrainLab.setFont (upic::type_theme::font (upic::type_theme::look().section));
    liveGrainLab.setColour(juce::Label::textColourId, juce::Colour(upic::text_theme::look().strong));
    liveGrainLab.setColour(juce::Label::backgroundColourId, juce::Colour(upic::text_theme::look().labelBackground));
    liveGrainSlider.setName("liveGrainSlider");
    liveGrainSlider.setNumDecimalPlacesToDisplay(0);
    liveGrainSlider.setTextValueSuffix(" ms");
    liveGrainSlider.setRange(li::kGrainMinMs, li::kGrainMaxMs, li::kGrainIntervalMs);
    liveGrainSlider.setValue((double) liveGrainMs, juce::dontSendNotification);
    liveGrainSlider.onValueChange = [this]{
        liveGrainMs = (int) liveGrainSlider.getValue();
        engine.setLiveGrainMs(liveGrainMs);
        scrubEngine.setLiveGrainMs(liveGrainMs);
    };
    addAndMakeVisible(liveGrainLab);
    addAndMakeVisible(liveGrainSlider);
    engine.setLiveGrainMs(liveGrainMs);
    scrubEngine.setLiveGrainMs(liveGrainMs);

    saveBtn.onClick = [this]{ saveFile(); };
    loadBtn.onClick = [this]{ loadFile(); };
    exportBtn.onClick = [this]{ renderWav(); };
    audioBtn.onClick = [this]{ showAudioSettings(); };
    settingsBtn.onClick = [this]{ showSettings(); };
    menuBtn.onClick = [this]{ showFileMenu (&menuBtn); };
    clearBtn.setTooltip("Clear every arc on the current page (asks first)");
    clearBtn.setColour(juce::TextButton::buttonColourId,   juce::Colour(0xff7a2a2a));
    clearBtn.setColour(juce::TextButton::buttonOnColourId, juce::Colour(0xff9a3a3a));
    clearBtn.onClick = [this]{ showClearWarning(); };
}

void MainComponent::showFileMenu (juce::Component* target)
{
    bool labActive = false;
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    labActive = isLabWorkspaceActive();
#endif
    juce::PopupMenu m;
    m.addItem (1, "Save...");
        m.addItem (2, "Open...");
        m.addSeparator();
        m.addItem (3, "Render WAV...");
        m.addItem (4, "Render stems...");
        m.addItem (14, "Export score... (issues)");
        // U12: the score had a hard copy - the page as drawn and its listing,
        // on one sheet, in the machine's own columns.
        m.addItem (21, "The page on a sheet (for printing)...");
        m.addItem (22, "The page listing");
        // U12: the machine printed its tables too. A child who is given a page
        // without the bank cannot look up what an arc's number means.
        m.addItem (23, "The banks on a sheet (for printing)...");
        // U12d: both booklets paginate, but a sheet is a PNG. One file the piece
        // can travel in is what a hard copy without a scanner needs.
        m.addItem (24, "The booklet as a PDF (page and banks)...");
#if GUERRERO_INTEGRATION
        // The workbench edits the canonical Guerrero document, so the menu
        // entry exists only when the engine is compiled in.
        m.addItem (16, "Guerrero workbench...");
#if UPIC_LAB_WORKSPACE
        // Phase 5: the shell and the laboratory share one recent-document
        // list, so the common File menu offers it in either workspace.
        {
            const auto recents = compositionlab::loadRecentDocuments (
                compositionlab::recentDocumentsFile());
            juce::PopupMenu recentDocs;
            for (int i = 0; i < recents.size() && i < 30; ++i)
            {
                const juce::File recentFile (recents[i]);
                recentDocs.addItem (400 + i,
                                    recentFile.getFileName() + "  ("
                                        + recentFile.getParentDirectory().getFileName()
                                        + ")");
            }
            if (recents.isEmpty())
                recentDocs.addItem (432, "No recent documents", false, false);
            recentDocs.addSeparator();
            recentDocs.addItem (430, "Load Guerrero composition...");
            recentDocs.addItem (431, "Clear recent documents", ! recents.isEmpty());
            m.addSubMenu ("Guerrero document", recentDocs);
        }
#endif
#endif
        m.addSeparator();
        m.addItem (5, "Audio settings...");
        m.addItem (6, "MIDI + OSC settings...");
        m.addItem (7, "Clear page...");
        // The fixed-size UI: every element keeps its default size and the
        // groups that do not fit move to the 3-dot overflow.
        m.addItem (15, snapUi ? "Snap the UI elements: on"
                              : "Snap the UI elements: off");
        // P11: the theme. The modern theme is the default; the historical
        // one is illustrative, not a verified reproduction. The choice is
        // remembered in the app's settings store ("theme").
        {
            juce::PopupMenu themeMenu;
            const auto activeTheme = upic::theme_registry::activeId();
            themeMenu.addItem (17, "Modern", true,
                               activeTheme == upic::theme_registry::ThemeId::modern);
            themeMenu.addItem (18, "Historical (illustrative)", true,
                               activeTheme == upic::theme_registry::ThemeId::historical);
            m.addSubMenu ("Theme", themeMenu);
        }
        // M4: the tuning - the scale the drawing snaps to. The arcs hold
        // frequencies, so a tuning does not retune what is already drawn.
        m.addSeparator();
        {
            juce::String label = "Import a Scala tuning...";
            if (tuning.custom)
            {
                juce::String now = tuning.describe();
                if (now.length() > 28) now = now.substring (0, 27) + "...";
                label += " (now: " + now + ")";
            }
            m.addItem (12, label);
        }
        if (tuning.custom)
            m.addItem (13, "Use 12-tone equal temperament");
        // v1.33.4 (L15, part 2): the undo. The menu is built when it opens,
        // so the steps are the ones that are really there.
        //
        // Phase 3: in the Lab workspace the open document is the thing being
        // edited, so the common menu's Undo/Redo move the shared Guerrero
        // document history (the same one the workbench and the lab use).
        if (labActive)
        {
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
            if (guerreroDocument.canUndo())
            {
                const std::string ul = guerreroDocument.nextUndoLabel();
                m.addItem (9, "Undo " + juce::String (ul.empty() ? "change" : ul));
            }
            if (guerreroDocument.canRedo())
            {
                const std::string rl = guerreroDocument.nextRedoLabel();
                m.addItem (10, "Redo " + juce::String (rl.empty() ? "change" : rl));
            }
#endif
        }
        else if (canUndo())
        {
            m.addItem (9, "Undo " + undoLabel());
            if (canRedo()) m.addItem (10, "Redo " + redoLabel());
        }
        // v1.33.4 (H3): the host's clock. The choice is the user's: the app's
        // own transport, or the DAW's (the plugin only - the stand-alone app
        // has no host to follow).
        if (pluginMode_)
            m.addItem (11, isFollowingHostTransport()
                              ? "Follow the host transport: on"
                              : "Follow the host transport: off");
        m.addItem (19, "Trace pitch from sample...");
        if (! pluginMode_ && ! labActive)
        {
            using Role = upic::NetworkSync::Role;
            juce::PopupMenu sync;
            sync.addSectionHeader ("Same page on every device. Audio stays local.");
            const juce::Component::SafePointer<MainComponent> ownerForSync (this);
            const auto addRole = [&] (const char* label, Role role)
            {
                sync.addItem (label, true, networkSync.role() == role,
                              [ownerForSync, role]
                {
                    if (ownerForSync) ownerForSync->setNetworkRole (role);
                });
            };
            addRole ("Off", Role::off);
            addRole ("Lead multicast group", Role::leader);
            addRole ("Follow multicast group", Role::follower);
            m.addSubMenu ("Network transport sync", sync);
        }
        if (! pluginMode_ && ! labActive)
            m.addItem ("Send score OSC to localhost:9001", true, scoreOscSender.active(),
                       [safe = juce::Component::SafePointer<MainComponent> (this)]
            {
                if (! safe) return;
                if (safe->scoreOscSender.active()) safe->scoreOscSender.close();
                else if (! safe->scoreOscSender.open())
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                        "Score OSC", "Could not open the local OSC output.");
            });
        if (! labActive)
        {
            const auto selectedId = score.getSelectedArc();
            const auto& arcs = curPage().arcs;
            const auto changeColour = [safe = juce::Component::SafePointer<MainComponent> (this),
                                       pageId = curPage().id, selectedId] (int mode, int chip)
            {
                if (! safe || safe->curPage().id != pageId) return;
                auto& page = safe->curPage();
                const auto found = std::find_if (page.arcs.begin(), page.arcs.end(),
                    [selectedId] (const upic::Arc& a) { return a.id == selectedId; });
                if (mode < 0 && found == page.arcs.end()) return;
                safe->beginEdit ("Change arc colours");
                {
                    const juce::ScopedLock lock (safe->dataLock);
                    if (mode < 0)
                    {
                        if (chip < 0) found->colour.reset();
                        else found->colour = upic::score_render::paletteColour (chip).getARGB();
                    }
                    else if (mode == 4)
                        page.paletteShift = (page.paletteShift + 1) % 12;
                    else
                        page.arcColourMode = mode;
                }
                safe->markModelChanged();
                safe->endEdit();
                safe->rebuildArcList();
                safe->score.repaint();
            };
            juce::PopupMenu colours;
            const char* const names[] { "Follow waveform", "Single colour", "By sample slot", "By arc" };
            for (int mode = 0; mode < 4; ++mode)
                colours.addItem (names[mode], true, curPage().arcColourMode == mode,
                                 [changeColour, mode] { changeColour (mode, 0); });
            colours.addItem ("Regenerate colours", curPage().arcColourMode != 0, false,
                             [changeColour] { changeColour (4, 0); });
            juce::PopupMenu chips;
            chips.addItem ("Use page colour", [changeColour] { changeColour (-1, -1); });
            for (int chip = 0; chip < 12; ++chip)
            {
                auto colour = upic::score_render::paletteColour (chip);
                chips.addItem (juce::PopupMenu::Item ("#" + colour.toDisplayString (false))
                                   .setColour (colour).setAction ([changeColour, chip] { changeColour (-1, chip); }));
            }
            colours.addSubMenu ("Selected arc", chips, selectedId > 0);
            m.addSubMenu ("Arc colours", colours);
            const auto selected = std::find_if (arcs.begin(), arcs.end(), [selectedId] (const upic::Arc& arc)
            {
                return arc.id == selectedId && arc.mode == 3;
            });
            if (selected != arcs.end())
            {
                const auto editPm = [safe = juce::Component::SafePointer<MainComponent> (this),
                                     pageId = curPage().id, selectedId] (auto edit)
                {
                    if (safe == nullptr || safe->curPage().id != pageId)
                        return;
                    auto& currentArcs = safe->curPage().arcs;
                    const auto arc = std::find_if (currentArcs.begin(), currentArcs.end(), [selectedId] (const upic::Arc& a)
                    {
                        return a.id == selectedId && a.mode == 3;
                    });
                    if (arc == currentArcs.end())
                        return;
                    safe->beginEdit ("Change PM routing");
                    {
                        const juce::ScopedLock lock (safe->dataLock);
                        edit (*arc);
                    }
                    safe->markModelChanged();
                    safe->endEdit();
                    safe->publishModelSnapshot();
                };
                namespace pm = upic::phase_modulation;
                juce::PopupMenu routing;
                routing.addItem ("Legacy serial", selected->pmRouting != 0, selected->pmRouting == 0,
                                 [editPm] { editPm ([] (upic::Arc& arc) { arc.pmRouting = 0; }); });
                for (size_t i = 0; i < pm::routings.size(); ++i)
                {
                    const int id = (int) i + 1;
                    routing.addItem (pm::routings[i].name, selected->pmRouting != id, selected->pmRouting == id,
                                     [editPm, id] { editPm ([id] (upic::Arc& arc) { arc.pmRouting = id; }); });
                }
                auto matrix = selected->pmMatrix.value_or (pm::Matrix {});
                if (! selected->pmMatrix)
                {
                    const auto settings = pm::voiceSettings (selected->pmOps,
                        { selected->pmRatio, selected->pmR2, selected->pmR3, selected->pmR4 },
                        { selected->pmIndex, selected->pmI2, selected->pmI3, selected->pmI4 }, selected->pmFeedback);
                    const auto* preset = pm::routingForId (selected->pmRouting);
                    const auto stages = preset != nullptr ? 4u : (unsigned int) settings.top;
                    for (size_t stage = 1; stage <= stages; ++stage)
                    {
                        const auto to = preset != nullptr ? (size_t) preset->destination[stage - 1] : stage - 1;
                        matrix.depth[stage][to] = (float) settings.depths[stage];
                        matrix.ratio[stage] = (float) settings.ratios[stage];
                    }
                    matrix.depth[stages][stages] = (float) (juce::MathConstants<double>::twoPi * settings.feedback);
                }
                routing.addItem ("Edit matrix...", true, selected->pmRouting == pm::kMatrixRoutingId,
                    [editPm, matrix, safe = juce::Component::SafePointer<MainComponent> (this)]
                    {
                        if (safe == nullptr)
                            return;
                        juce::DialogWindow::LaunchOptions window;
                        window.dialogTitle = "PM routing matrix";
                        window.dialogBackgroundColour = upic::uiBackground();
                        window.componentToCentreAround = safe.getComponent();
                        window.useNativeTitleBar = true;
                        window.escapeKeyTriggersCloseButton = true;
                        window.resizable = false;
                        window.content.setOwned (new PmMatrixEditor (matrix, [editPm] (pm::Matrix updated)
                        {
                            editPm ([updated] (upic::Arc& arc)
                            {
                                arc.pmMatrix = updated;
                                arc.pmRouting = pm::kMatrixRoutingId;
                            });
                        }));
                        window.launchAsync();
                    });
                const auto* active = pm::routingForId (selected->pmRouting);
                if (active != nullptr || selected->pmRouting == pm::kMatrixRoutingId)
                {
                    routing.addSeparator();
                    for (size_t stage = 0; stage < selected->pmStageEnvelopes.size(); ++stage)
                    {
                        juce::PopupMenu choices;
                        const auto addEnvelope = [&] (int id, const juce::String& name)
                        {
                            const bool checked = selected->pmStageEnvelopes[stage] == id;
                            choices.addItem (name, ! checked, checked, [editPm, stage, id]
                            {
                                editPm ([stage, id] (upic::Arc& arc) { arc.pmStageEnvelopes[stage] = id; });
                            });
                        };
                        addEnvelope (0, "Shared index envelope");
                        for (const auto& envelope : envelopes)
                            if (envelope.id > 0)
                                addEnvelope (envelope.id, envelope.name);
                        const auto destination = active != nullptr
                            ? " to " + juce::String (active->destination[stage]) : juce::String();
                        routing.addSubMenu ("Operator " + juce::String ((int) stage + 1)
                                            + destination + " envelope", choices);
                    }
                }
                if (active || selected->pmRouting == pm::kMatrixRoutingId)
                {
                    juce::PopupMenu local;
                    for (size_t op = 0; op < selected->pmLocal.size(); ++op)
                    {
                        const auto label = op == 0 ? juce::String ("Carrier") : "Operator " + juce::String ((int) op);
                        const auto curve = selected->pmLocal[op];
                        local.addItem (label + " envelope...", true, ! curve.empty(),
                            [editPm, op, label, curve, safe = juce::Component::SafePointer<MainComponent> (this)]
                            {
                                if (safe == nullptr) return;
                                juce::DialogWindow::LaunchOptions window;
                                window.dialogTitle = label + " local envelope";
                                window.dialogBackgroundColour = upic::uiBackground();
                                window.componentToCentreAround = safe.getComponent();
                                window.content.setOwned (new OperatorEnvelopeEditor (curve, [editPm, op] (auto updated)
                                {
                                    editPm ([&] (upic::Arc& arc) { arc.pmLocal[op] = std::move (updated); });
                                }));
                                window.launchAsync();
                            });
                        if (! curve.empty())
                            local.addItem ("Clear " + label.toLowerCase() + " envelope", [editPm, op]
                            {
                                editPm ([op] (upic::Arc& arc) { arc.pmLocal[op].clear(); });
                            });
                    }
                    routing.addSubMenu ("Operator-local envelopes", local);
                }
                m.addSubMenu ("Selected arc PM routing", routing);
            }
        }
        // v1.33.4 (M28): the long jobs (the render, the stems, the decode,
        // the save) run on a worker thread, so they can be stopped.
        if (jobRunning())
        {
            m.addSeparator();
            m.addItem (8, "Cancel the job (" + jobLabel() + ")");
        }
        // v1.31 (U3): the UPIC could transform a composition. The reverse is
        // already here (the Rev button); these are the pitch transforms.
        juce::PopupMenu transform;
        transform.addItem (101, "Transpose up an octave");
        transform.addItem (102, "Transpose down an octave");
        transform.addItem (103, "Transpose up a semitone");
        transform.addItem (104, "Transpose down a semitone");
        transform.addSeparator();
        transform.addItem (105, "Invert the pitch (mirror the contour)");
        transform.addSeparator();
        transform.addItem (106, "Retrograde (mirror it in time)");
        transform.addItem (107, "Augment (stretch it in time x2)");
        transform.addItem (108, "Diminish (compress it in time x0.5)");
        m.addSubMenu ("Transform the page...", transform);
        // WP8: the geometric transforms of the drawn curve. The UPIC's page
        // was a surface: a drawing could be turned, mirrored, aligned,
        // stretched and repeated on it.
        juce::PopupMenu drawing;
        fillTransformMenu (drawing, 200);
        m.addSubMenu ("Transform the drawing...", drawing);
        // WP9: the Convert As commands. A drawn shape can become a
        // wavetable, an envelope or a frequency table - as a NEW asset; the
        // old one stays what it was.
        juce::PopupMenu convert;
        fillConvertMenu (convert, 300);
        m.addSubMenu ("Convert as...", convert);
        // D7: the page's guide layers - one transaction, one undo step.
        juce::PopupMenu guidesMenu;
        guidesMenu.addItem (401, "Add horizontal guide at playhead");
        guidesMenu.addItem (402, "Add vertical guide at playhead");
        guidesMenu.addItem (403, "Remove all guides");
        m.addSubMenu ("Guides", guidesMenu);
        juce::Component::SafePointer<MainComponent> sp (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target),
            [sp] (int r) {
                if (sp == nullptr || r == 0) return;
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
                if (r >= 400 && r < 430)
                {
                    const auto recents = compositionlab::loadRecentDocuments (
                        compositionlab::recentDocumentsFile());
                    const int index = r - 400;
                    if (index >= 0 && index < recents.size())
                        sp->loadGuerreroDocumentFromFile (juce::File (recents[index]));
                    return;
                }
#endif
                switch (r)
                {
                    case 1: sp->saveFile(); break;
                    case 2: sp->loadFile(); break;
                    case 3: sp->renderWav(); break;
                    case 4: sp->exportStems(); break;
                    case 14: sp->showExportInspector(); break;
                    case 21: sp->printScoreWithDialog(); break;   // U12
                    case 22: sp->showScoreListing(); break;        // U12
                    case 23: sp->printBankSheet(); break;          // U12
                    case 24: sp->saveBookAsPdf(); break;           // U12d
#if GUERRERO_INTEGRATION
                    case 16: sp->showGuerreroWorkbench(); break;
#if UPIC_LAB_WORKSPACE
                    case 430: sp->loadGuerreroDocumentWithDialog(); break;
                    case 431: sp->clearRecentGuerreroDocuments(); break;
#endif
#endif
                    case 5: sp->showAudioSettings(); break;
                    case 6: sp->showSettings(); break;
                    case 7: sp->showClearWarning(); break;
                    case 8: sp->cancelJob(); break;   // v1.33.4 (M28)
                    case 9:
                        // Phase 3: in the Lab workspace the menu's Undo moves
                        // the shared Guerrero document history.
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
                        if (sp->isLabWorkspaceActive())
                            sp->undoGuerreroDocument();
                        else
#endif
                            sp->undo();
                        break;                        // v1.33.4 (L15)
                    case 10:
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
                        if (sp->isLabWorkspaceActive())
                            sp->redoGuerreroDocument();
                        else
#endif
                            sp->redo();
                        break;                        // v1.33.4 (L15)
                    case 11: sp->setFollowHostTransport (! sp->isFollowingHostTransport());
                             break;                    // v1.33.4 (H3)
                    case 12: sp->importScalaTuning(); break;  // M4
                    case 13: sp->applyTuning (upic::Tuning{}); break;  // M4
                    case 15:
                        sp->snapUi = ! sp->snapUi;
                        sp->saveSessionSettings();
                        sp->resized();
                        sp->flash (sp->snapUi
                                       ? "The UI snaps to its default sizes"
                                       : "The UI follows the window again");
                        break;
                    case 17:
                        sp->selectTheme (upic::theme_registry::ThemeId::modern);
                        break;
                    case 18:
                        sp->selectTheme (upic::theme_registry::ThemeId::historical);
                        break;
                    case 19:
                        sp->showPitchTraceDialog();
                        break;
                    case 401:
                        sp->addGuideAtPlayhead (false);
                        break;
                    case 402:
                        sp->addGuideAtPlayhead (true);
                        break;
                    case 403:
                        sp->removeAllGuides();
                        break;
                    default:
                        // WP8: the transform menu's items are 200 and up.
                        // WP9: the convert menu's items are 300 and up.
                        if (r >= 300) sp->convertAs (r - 300);
                        else if (r >= 200) sp->transformArcs (r - 200);
                        else sp->transformPage (r);
                        break;
                }
            });
}

void MainComponent::buildCombos()
{
    // --- combos ---
    addAndMakeVisible(pageBox);
    // M37: the Tool dropdown is gone from the UI; the drawing tools are
    // direct buttons in their own toolbar card. Keep toolBox as a hidden
    // compatibility child (the self-test still drives its legacy IDs).
    addChildComponent(toolBox);
    toolBox.setVisible(false);
    addAndMakeVisible(waveBox); addAndMakeVisible(envBox);
    // U10: the dynamic the next stroke is drawn under. The machine's label was
    // a name from a list (Médigue :129, 134); the knob beside it stays free, so
    // picking a name snaps the dial and drawing under no name leaves it alone.
    addAndMakeVisible(dynBox);
    dynBox.setName("dynBox");
    dynBox.setTooltip("The dynamic this stroke is drawn under.\n"
                      "The UPIC's arcs were labelled before they were\n"
                      "drawn, and the label's intensity came from the\n"
                      "ppp...fff list. Choosing a name sets the level;\n"
                      "moving the knob by hand leaves the list.\n"
                      "The level each name means is this app's own -\n"
                      "the machine's scale carried no figures to read.");
    for (int i = 0; i < upic::dynamics::count(); ++i)
        dynBox.addItem (juce::CharPointer_UTF8 (upic::dynamics::name (i)), i + 1);
    dynBox.onChange = [this]{
        const int id = dynBox.getSelectedId();
        const int index = (id >= 1 && id <= upic::dynamics::count())
                              ? id - 1 : upic::dynamics::kContinuous;
        score.setCurrentDynamic (index);
        if (index >= 0)
        {
            drawIntensity = (float) upic::dynamics::level (index);
            intenSlider.setValue (drawIntensity, juce::dontSendNotification);
        }
        pushVoice();
    };
    // F2/F3: the editor selectors live in the LibraryManager rows (see
    // buildEditors), which places them; they are not added here.
    addAndMakeVisible(pageAddBtn); addAndMakeVisible(pageDupBtn); addAndMakeVisible(pageDelBtn);

    toolBox.setName ("toolBox"); // hidden legacy tool selector
    toolBox.addItem("Draw", 1); toolBox.addItem("Line", 2); toolBox.addItem("Sine", 3);
    toolBox.addItem("Select/Move", 4); toolBox.addItem("Erase", 5);
    toolBox.addItem("Sieve zone", 6);
    toolBox.addItem("Polyline", 7);
    toolBox.addItem("Shape", 8);
    toolBox.addItem("Cut/Join", 9);
    toolBox.addItem("Stamp", 10);
    toolBox.addItem("Measure", 11);
    toolBox.addItem("Points", 12);
    toolBox.setSelectedId(1, juce::dontSendNotification);
    toolBox.onChange = [this]{
        setDrawingTool (toolBox.getSelectedId() - 1);
    };

    pageAddBtn.onClick = [this]{
        {
            juce::ScopedLock l(dataLock);
            // v1.33.4 (H13): the piece format caps the page count, so the page
            // that does not fit is refused here instead of being dropped when
            // the piece is loaded again.
            if ((int) pages.size() >= upic::limits::kMaxPages)
            {
                flash ("A piece holds at most " + juce::String (upic::limits::kMaxPages)
                       + " pages (the limit) - delete one before adding another");
                return;
            }
            upic::Page p; p.durationSec = curPage().durationSec;
            // P0.1f: the new page gets an identity of its own. It is a new
            // page, not a copy of the one it was made next to.
            p.id = nextPageIdLocked();
            pages.insert(pages.begin() + currentPage + 1, p);
            currentPage++;
            seekPlayhead(0.0);
            bumpPageEpoch();
        }
        // Inserting a page shifts every later page index. A frequency-table
        // editor is bound to one captured page/space, so close it instead of
        // letting a later commit land on a different page.
        invalidateFreqTableDestination();
        publishModelSnapshot();
        refreshBoxes(); refreshScoreBinding();
    };
    pageDupBtn.onClick = [this]{
        {
            juce::ScopedLock l(dataLock);
            // v1.33.4 (H13): the same page cap (see pageAddBtn).
            if ((int) pages.size() >= upic::limits::kMaxPages)
            {
                flash ("A piece holds at most " + juce::String (upic::limits::kMaxPages)
                       + " pages (the limit) - delete one before duplicating one");
                return;
            }
            // P0.1f: the copy is a page of its own, so it gets its own id.
            // Two pages with one id would make the identity useless.
            upic::Page copy = curPage();
            copy.id = nextPageIdLocked();
            pages.insert(pages.begin() + currentPage + 1, copy);
            currentPage++;
            seekPlayhead(0.0);
            bumpPageEpoch();
        }
        invalidateFreqTableDestination();
        publishModelSnapshot();
        refreshBoxes(); refreshScoreBinding();
    };
    pageDelBtn.onClick = [this]{
        if (pages.size() <= 1) return;
        {
            juce::ScopedLock l(dataLock);
            pages.erase(pages.begin() + currentPage);
            currentPage = juce::jlimit(0, (int)pages.size() - 1, currentPage);
            seekPlayhead(0.0);
            bumpPageEpoch();
        }
        invalidateFreqTableDestination();
        publishModelSnapshot();
        refreshBoxes(); refreshScoreBinding();
    };
    pageBox.onChange = [this]{
        const int id = pageBox.getSelectedId();
        bool changed = false;
        {
            juce::ScopedLock l(dataLock);
            if (id >= 1 && id <= (int)pages.size())
            {
                currentPage = id - 1;
                tempoSlider.setValue (pages[(size_t) currentPage].tempoBpm, juce::dontSendNotification);
                seekPlayhead(0.0);
                bumpPageEpoch();
                markModelChanged(); // v1.15: a page change replaces the sound -> fade across it
                changed = true;
            }
        }
        if (changed)
        {
            publishModelSnapshot();
            refreshScoreBinding();
            refreshPerformanceView();   // WP8: the performance view follows the page
            updateWorkspaceMarker();    // WP9: the workspace marks the playing page
        }
    };
}

void MainComponent::buildToolbarControls()
{
    // v1.26: the toolbar is the current voice AND a live editor for the
    // selected arcs. Wave / env / intensity / Ref changes apply to every
    // selected arc, so the toolbar no longer silently edits only new strokes.
    auto applyWaveToSelection = [this]{
        pushVoice();
        const auto ids = score.getSelectedArcs();
        const int idx = waveBox.getSelectedId() - 1;
        if (ids.empty() || idx < 0 || idx >= (int) waveforms.size()) return;
        const int wid = waveforms[(size_t) idx].id;
        {
            juce::ScopedLock l(dataLock);
            for (auto& a : curPage().arcs)
                if (std::find(ids.begin(), ids.end(), a.id) != ids.end())
                    a.waveformId = wid;
        }
    publishModelSnapshot();
        score.repaint();
        refreshLibraryBoxes(); // F2: the use counts moved
    };
    auto applyEnvToSelection = [this]{
        pushVoice();
        const auto ids = score.getSelectedArcs();
        const int idx = envBox.getSelectedId() - 1;
        if (ids.empty() || idx < 0 || idx >= (int) envelopes.size()) return;
        const int eid = envelopes[(size_t) idx].id;
        {
            juce::ScopedLock l(dataLock);
            for (auto& a : curPage().arcs)
                if (std::find(ids.begin(), ids.end(), a.id) != ids.end())
                    a.envelopeId = eid;
        }
    publishModelSnapshot();
        score.repaint();
        refreshLibraryBoxes(); // F3: the use counts moved
    };
    waveBox.onChange = applyWaveToSelection;
    envBox.onChange = applyEnvToSelection;
    // U7e: the sixth handler of the class, and the one the controls-file sweep could
    // not see because it is wired here rather than in MainComponentControls.cpp. The
    // envelope is fetched from the snapshot's arc per render (UpicEngine.cpp:467), so
    // the handover stays continuous.
    pmIndexEnvBox.onChange = [this]{
        runEdit ("PM index envelope", [this]{
            const int id = pmIndexEnvBox.getSelectedId();
            const int envId = (id >= 2 && id - 2 < (int) envelopes.size())
                                  ? envelopes[(size_t)(id - 2)].id : 0;
            const auto ids = score.getSelectedArcs();
            if (! ids.empty())
            {
                {
                    const juce::ScopedLock sl (dataLock);
                    for (auto& a : curPage().arcs)
                        if (std::find (ids.begin(), ids.end(), a.id) != ids.end())
                            a.pmIndexEnv = envId;
                }
                markModelChanged();
                publishModelSnapshot (true);
            }
            pushVoice();
            refreshLibraryBoxes(); // F3: a PM-index reference is a use too
        });
    };

    waveEditBox.onChange = [this]{
        if (refreshingControls) return; // a refresh is not a command
        // The manager's selector is shared by the piece bank and the user
        // library. A library row has its own id space; selecting one must
        // never change the piece's selected wavetable.
        if (waveLib.source() != LibraryManager::Source::Piece) return;
        int idx = waveEditBox.getSelectedId() - 1;
        // v1.33.4 (M22): bind() replaces the change callback, so the mark
        // has to be passed here too
        if (idx >= 0 && idx < (int)waveforms.size()) { document.selection().wave = waveforms[(size_t)idx].id; waveEd.bind(&waveforms, &document.selection().wave, [this]{ markModelChanged(); }); waveBox.setSelectedId(idx + 1, juce::dontSendNotification); pushVoice(); }
        updateWaveButtonColours();
    };
    envEditBox.onChange = [this]{
        if (refreshingControls) return; // a refresh is not a command
        // As with the wavetable selector, a user-library row is not a
        // piece-envelope selection.
        if (envLib.source() != LibraryManager::Source::Piece) return;
        int idx = envEditBox.getSelectedId() - 1;
        if (idx >= 0 && idx < (int)envelopes.size()) { document.selection().envelope = envelopes[(size_t)idx].id; envEd.bind(&envelopes, &document.selection().envelope, [this]{ markModelChanged(); }); envBox.setSelectedId(idx + 1, juce::dontSendNotification); pushVoice(); }
    };

    // --- sliders ---
    addAndMakeVisible(durSlider); addAndMakeVisible(masterSlider); addAndMakeVisible(intenSlider);
    durSlider.setName ("durSlider");
    addAndMakeVisible(durLab); addAndMakeVisible(masterLab); addAndMakeVisible(intenLab);
    addAndMakeVisible(timeLab); addAndMakeVisible(statusLab);

    // v1.31 (U2): the page duration runs from the UPIC's micro-time end
    // (a few milliseconds) to its macro-time end (12 minutes; WP10 lifts the
    // clone's ceiling to an hour). A linear slider over that range would be
    // useless at the top, so the travel is skewed: 30 s sits in the middle
    // and the value box takes an exact number.
    durSlider.setRange (upic::kMinPageSeconds, upic::kMaxPageSeconds, 0.005);
    durSlider.setSkewFactorFromMidPoint (30.0);
    durSlider.setValue (30.0, juce::dontSendNotification);
    durSlider.setNumDecimalPlacesToDisplay (3);
    durSlider.setTextValueSuffix (" s");
    durSlider.onValueChange = [this]{
        // U7n (2026-12-30) answered the question U7b deliberately left open: a
        // page's length is one undo step, signed like every other edit. The
        // guard is the tempo's shape (MainComponentControls.cpp:2870) - a tick
        // that lands on the length the page holds writes nothing, so nothing
        // is signed and the dispatcher's own comparison is not even reached.
        // The playhead clamp stays inside the lock, which is origin/main's shape:
        // curPage() must not be read after the lock is released.
        runEdit ("Page length", [this]
        {
            const double secs = durSlider.getValue();
            {
                const juce::ScopedLock l(dataLock);
                if (std::abs (curPage().durationSec - secs) < 1e-6) return;
                curPage().durationSec = secs;
                // v1.18: the audio thread owns the playhead while playing, so clamp
                // the value the UI shows and ask the audio thread to move with it
                if (displayPlayhead() > secs)
                    seekPlayhead (secs);
            }
            markModelChanged();
        });
        // U7b: the page's length goes out as a continuous handover. Nothing
        // published before, so the sounding snapshot kept the old end until the
        // publisher's 2 s safety net, and the page boundary the ear was
        // approaching was the one from before the edit. Continuous because the
        // machine did not reload for this either (McCormack p.131) - the engine
        // re-reads the page's bounds per render block, so the new length is
        // heard in the next block with the voices where they are. Since U7n the
        // edit also moves the epoch: the handover below carries the step's own
        // stamp, the way the ambitus and the warp handovers do.
        publishModelSnapshot (true);
        // The page pointer stays valid, so keep the score selection.
        score.repaint();
#if GUERRERO_INTEGRATION
        if (guerreroWorkbench.isVisible())
            refreshGuerreroWorkbench();
#endif
    };
    // A drag is one edit: the ticks between the edges join the command the
    // gesture opened, the shape U7g landed for the tempo.
    durSlider.onDragStart = [this] { beginEdit ("Page length"); };
    durSlider.onDragEnd   = [this] { endEdit(); };
    masterSlider.setRange(0.0, 1.5, 0.01); masterSlider.setValue(0.8, juce::dontSendNotification);
    masterSlider.onValueChange = [this]{ masterGain.store((float) masterSlider.getValue()); };
    intenSlider.setRange(0.05, 1.0, 0.01); intenSlider.setValue(0.8, juce::dontSendNotification);
    intenSlider.onValueChange = [this]{
        drawIntensity = (float) intenSlider.getValue();
        pushVoice();
        const auto ids = score.getSelectedArcs();
        if (ids.empty()) return;
        {
            juce::ScopedLock l(dataLock);
            for (auto& a : curPage().arcs)
                if (std::find(ids.begin(), ids.end(), a.id) != ids.end())
                    a.intensity = drawIntensity;
        }
    publishModelSnapshot();
        score.repaint();
    };
    // F11 (2026-11-18): the levels are knobs now. The knob draws its own
    // value on its face (and takes a typed value on a double click), so the
    // old right-aligned value boxes are gone.
    // The full numeric-slider palette is applied once in the constructor,
    // after every control group (including Scrub and overlays) is built.
}

//==============================================================================
// v1.16: the latency the host has to compensate for the current page.
//
// The score paths (osc, sample varispeed, sample granular) have no delay at
// all, while the live paths do: the granular reads 220 ms behind the write
// head, the tape shifter 40-200 ms (its re-anchor window) and the phase
// vocoder a 1024-sample prime. The host can only compensate ONE number for
// the whole plugin, so:
//   - if the page mixes a zero-delay path with a delayed one, nothing is
//     reported (0) - the score must stay sample-accurate against the
//     project, and a single number could not satisfy both paths anyway;
//   - if every audible path is delayed, the largest delay is reported, so
//     the host can align the plugin with the input it came from.
int MainComponent::liveLatencySamples() const
{
    const auto& pg = curPage();
    int maxDelayed = 0;
    bool anyZeroDelay = false;
    bool anyArc = false;

    for (const auto& a : pg.arcs)
    {
        if (a.muted || a.points.size() < 2) continue;
        anyArc = true;

        double sec = 0.0;
        if (a.mode == 2) // live input
        {
            // v1.33.4 (M24): the arc's own algorithm wins over the tab's
            // setting - the same rule the DSP uses (UpicEngine::effectiveMode).
            // The old code consulted only the global setting, so a page with
            // a per-arc override reported the wrong latency to the host.
            switch (engine.effectiveMode (a, engine.getLivePitchMode()))
            {
                case 0:  sec = upic::GrainShifter::kLagSec; break;   // 220 ms
                case 1:  sec = 0.5 * (upic::TapeShifter::kLagMinSec
                                    + upic::TapeShifter::kLagMaxSec); break; // 120 ms (the window's middle)
                default: sec = (double) upic::VocoderCore::kPrime / audioSampleRate(); break; // ~21 ms
            }
        }
        else if (a.mode == 1 && engine.effectiveMode (a, engine.getSamplePitchMode()) == 2)
        {
            sec = (double) upic::VocoderCore::kPrime / audioSampleRate(); // the sample vocoder's prime
        }

        if (sec <= 0.0) anyZeroDelay = true;
        else maxDelayed = juce::jmax(maxDelayed, (int) std::ceil(sec * audioSampleRate()));
    }

    if (! anyArc || anyZeroDelay) return 0;
    return maxDelayed;
}

void MainComponent::timerCallback()
{
    ++timerTicks;
    updateUndoRedoButtons();
    if (timerTicks % 30 == 0)
    {
        score.refreshUnderlayImage();
        for (auto& canvas : workspaceScores) canvas->refreshUnderlayImage();
    }
    // M6: the audio thread's messages to the message thread. They arrive in
    // the preallocated mailbox (no allocation on the audio thread) and are
    // taken out here, on the message thread.
    drainAudioMessages();
#if GUERRERO_INTEGRATION && UPIC_LAB_WORKSPACE
    // Phase 4: free any lab audition snapshot the audio thread has retired.
    labPlaybackPublisher.drain();
#endif
    if (seqRecording) sequenceRecordTick();   // WP4
    // Refresh the cached input count (device/add-remove happens here on the
    // message thread; the audio tap only reads the atomic). In plugin mode the
    // processor keeps it fresh from the host's input bus instead.
    if (! pluginMode_)
    {
        if (auto* dev = currentAudioDevice())
            numLiveInputs = dev->getActiveInputChannels().countNumberOfSetBits();
        else
            numLiveInputs = 0;
    }

    juce::ScopedLock l(dataLock);
    // v1.21: the arc list follows the model (the rows are rebuilt only when
    // something changed - not on every timer tick)
    if (arcListDirty) rebuildArcList();
    // the panel's selection follows the canvas's (multi-selection included)
    {
        const auto sel = score.getSelectedArcs();
        if (sel != document.selection().arcSelection)
        {
            document.selection().arcSelection = sel;
            document.selection().arc = sel.empty() ? -1 : sel.front();
            arcListPanel.setSelectedArcs (currentPage, sel);
        }
    }
    // v1.23: the MIDI input - the message thread picks up what arrived
    handleMidi();
    // v1.29: the phone stopped sending scrub positions - end the gesture
    updateExternalScrub (juce::Time::getMillisecondCounterHiRes());
    // v1.25 (wave 22): scrub smoothing. The jog target decays; the smoothed
    // velocity drives the playhead. Hysteresis keeps a resting jog at zero.
    updateMidiScrub();
    // v1.18 (wave 15): publish the immutable model the audio thread renders
    // from.
    //
    // v1.33.4 (M22): only when the model actually changed. The timer used
    // to deep-copy every page, arc, waveform and envelope on EVERY tick -
    // 30 times a second, even while nothing changed and even with the
    // plugin editor closed. The epoch moves when the model changes
    // (markModelChanged), so the copy happens when there is something new
    // to copy.
    //
    // R3.4: the epoch is the signal here, not the revision. The revision
    // moves once per command now, and a drag is one command - so the
    // revision would not move until the drag ended, and the audio would
    // follow the gesture only when the mouse came up. The epoch moves
    // with every change, so the drag is heard while it is drawn.
    //
    // The safety net: a publish every 2 s even when the epoch did not
    // move. A change path that forgets to mark itself would then be silent
    // for at most 2 s instead of forever.
    //
    // R6.2: the policy is the publisher's now - the epoch signal and the
    // 2 s safety net live with the handover they guard.
    if (!(muteWhileDragging && arcEditing.load(std::memory_order_relaxed)))
    {
        const auto ep = document.epoch();
        const auto nowMs = (uint64_t) juce::Time::getMillisecondCounter();
        if (snapshotPublisher.shouldPublish (ep, nowMs))
            publishModelSnapshot();
    }
    const double dur = curPage().durationSec;
    const bool revNow = playRate.load(std::memory_order_relaxed) < 0.0;
    const juce::String timeText = (revNow ? juce::String("REV ") : juce::String()) + juce::String(displayPlayhead(), 1) + " / " + juce::String(dur, 1) + " s";
    if (timeText != lastTimeText)
    {
        lastTimeText = timeText;
        timeLab.setText (timeText, juce::dontSendNotification);
    }

    // v1.16: the latency the host has to compensate for this page (0 = the
    // score is sample-accurate). Shown in the status line so the delay is
    // never a surprise.
    const int latSamples = liveLatencySamples();

    juce::String s;
    // v1.33.4 (M28): a running job has the first word - the user must see
    // that the app is working and how far it is. A silent job (the recovery
    // snapshot, L15) keeps out of the way: it runs every half minute and
    // must not keep interrupting the user.
    const auto job = jobs.current();
    if (jobRunning() && ! (job != nullptr && job->silent))
    {
        s = jobLabel() + " " + juce::String (jobProgress()) + "%"
            + (job != nullptr && job->cancelled.load (std::memory_order_relaxed)
                   ? " (cancelling...)" : " (File -> Cancel the job)");
    }
    else if (juce::Time::getMillisecondCounter() < flashUntilMs)
    {
        s = flashMsg; // transient feedback (file dialogs overwrite status otherwise)
    }
    else
    {
        s = "Page " + juce::String(currentPage + 1) + "/" + juce::String((int) pages.size())
          + " | " + juce::String((int) curPage().arcs.size()) + " arcs"
          + (curPage().zones.empty() ? juce::String()
             : " | " + juce::String((int) curPage().zones.size()) + " zone(s)");
        if (seqPages) s += " | SEQ";
        // v1.33.4 (H3): the host's clock - the user has to see which clock
        // the transport runs on. v1.33.4 (H4): the MIDI jog has the
        // transport while it runs, so it says so instead.
        if (scrubActive) s += " | SCRUB";
        else if (followHostTransport.load (std::memory_order_relaxed)) s += " | HOST";
        if (recordPressure) s += " | PRESS";
        if (timeGrid > 0) s += " | GRID " + juce::String(timeGrid, 0) + "/s";
        if (stickiness < 0.999) s += " | STICK " + juce::String((int) std::round(stickiness * 100)) + "%";
        if (numLiveInputs.load() > 0) s += " | IN";
        if (latSamples > 0)
            s += " | LAT " + juce::String((int) std::round(latSamples / audioSampleRate() * 1000.0)) + "ms";
        if (monitoring.load()) s += " | MON";
        if (networkSync.role() == upic::NetworkSync::Role::leader) s += " | Sync leader";
        if (networkSync.role() == upic::NetworkSync::Role::follower)
            s += networkSync.locked() ? " | Sync follower" : " | Finding leader";
        if (osc.isListening()) s += " | OSC " + juce::String (osc.getPort());
        if (osc.isMulticastListening()) s += " | MCAST";
        if (capturing.load())
            s += " | CAP " + juce::String((double) capPos.load() / juce::jmax(1.0, capRate), 1) + "s";
        if (sieveOn)
        {
            s += " | SIEVE m" + juce::String(sieveM) + " {";
            for (size_t i = 0; i < sieveR.size(); ++i)
                s += (i > 0 ? "," : "") + juce::String(sieveR[i]);
            s += "}";
        }
        s += "  --  ";
        int sel = score.getSelectedArc();
        const int nsel = (int) score.getSelectedArcs().size();
        if (sel >= 0)
        {
            for (auto& a : curPage().arcs) if (a.id == sel)
            {
                s += "Sel #" + juce::String(a.id);
                if (nsel > 1) s += " (+" + juce::String(nsel - 1) + " more)";
                if (a.mode == 1)
                {
                    // M5: the material's Ref is the slot's (the material's
                    // base pitch), so that is what the line shows.
                    double matRef = a.refFreq;
                    for (const auto& sl : sampleSlots)
                        if (sl.id == a.sampleId && sl.refFreq > 0.0) { matRef = sl.refFreq; break; }
                    s += "  [SAMPLE s" + juce::String(a.sampleId) + " ref "
                       + juce::String(matRef, 0) + "Hz]";
                }
                else
                    s += "  v" + juce::String(a.waveformId);
                s += " e" + juce::String(a.envelopeId) + "  int " + juce::String(a.intensity, 2)
                   + (a.muted ? " MUTED" : "")
                   + " [" + juce::String(a.startTime(), 1) + "-" + juce::String(a.endTime(), 1) + "s]";
                break;
            }
        }
        else s += "draw curves; assign voice per arc.";
    }
    if (s != lastStatusText)
    {
        lastStatusText = s;
        statusLab.setText (s, juce::dontSendNotification);
    }
    // v1.34.5: the status card is measured to its text. Re-flow the cards
    // when the string needs materially more or less room (a selection, a
    // job, an indicator); the band keeps the per-tick drag updates - which
    // only move a digit - from re-laying out. The re-flow is async: the
    // timer holds the model lock, and layout reads the UI only.
    const uint64_t __nowMs = (uint64_t) juce::Time::getMillisecondCounter();
    if (! statusLayoutPending && statusLab.getWidth() > 0
        && __nowMs - lastStatusLayoutMs >= 750)
    {
        const float sc = appLaf.uiScale;
        const int textW = juce::GlyphArrangement::getStringWidthInt (
            appLaf.getLabelFont (statusLab), s);
        const int need = juce::jmax (
            (int) std::lround ((float) kStatusMinWidthDp * sc),
            textW + (int) std::lround (22.0f * sc));
        const int have = statusLab.getWidth();
        if (need > have + juce::jmax (8, have / 6)
            || need < have - juce::jmax (16, have / 4))
        {
            statusLayoutPending = true;
            lastStatusLayoutMs = __nowMs;
            postToMessageThread ([] (MainComponent& component)
            {
                component.statusLayoutPending = false;
                component.resized();
            });
        }
    }
    {
        const double ph = displayPlayhead();
        if (transportActive() || scrubActive
            || std::abs (ph - lastScoreRepaintPlayhead) > 1.0e-4)
        {
            lastScoreRepaintPlayhead = ph;
            ++scoreTimerRepaintRequestCount;
            score.repaint();
        }
    }
    // WP8: the performance view follows the app's transport. The view owns
    // no clock of its own: the app pushes the state and the playhead's path
    // into it, so there is still exactly one transport.
    if (perfView.isVisible())
    {
        refreshPerformanceTransport();
        if (transportActive())
            perfView.addTrajectoryPoint (currentPage, displayPlayhead(),
                                         juce::Time::getMillisecondCounterHiRes() * 0.001);
    }

    // v1.16: publish the latency the host has to compensate. The host can
    // only take one number, and it must not change per block - so it is
    // published from here (the message thread) when the page or the pitch
    // mode changed.
    publishLatency();

    // v1.33.4 (L15, part 3): the crash-recovery snapshot. It writes itself
    // at most every 30 s, and only when the piece has unsaved changes and
    // the model moved since the last snapshot.
    maybeWriteRecoverySnapshot();

    // v1.33.4 (H3): the host's transport drives the app when the mode is on
    applyHostTransport();

    // v1.36: idle at 10 Hz; the 30 Hz pace is only needed while a gesture is
    // running (the score paint and the status digits move then).
    const int wantHz = (transportActive() || scrubActive || seqRecording) ? 30 : 10;
    if (wantHz != timerHzNow)
    {
        timerHzNow = wantHz;
        startTimerHz (wantHz);
    }
}

void MainComponent::publishLatency()
{
    if (! onLatencyChanged) return;
    const int lat = liveLatencySamples();
    if (lat != publishedLatency)
    {
        publishedLatency = lat;
        onLatencyChanged(lat);
    }
}

//==============================================================================
void MainComponent::transformPage (int op)
{
    // 0 = transpose, 1 = invert (pitch), 2 = retrograde (time), 3 = scale (time)
    int kind = 0;
    double semitones = 0.0;
    double factor = 1.0;
    juce::String what;

    switch (op)
    {
        case 101: kind = 0; semitones =  12.0; what = "transposed up an octave"; break;
        case 102: kind = 0; semitones = -12.0; what = "transposed down an octave"; break;
        case 103: kind = 0; semitones =   1.0; what = "transposed up a semitone"; break;
        case 104: kind = 0; semitones =  -1.0; what = "transposed down a semitone"; break;
        case 105: kind = 1; what = "inverted (the pitch mirrored)"; break;
        case 106: kind = 2; what = "retrograded (the time mirrored)"; break;
        case 107: kind = 3; factor = 2.0; what = "augmented (twice as long)"; break;
        case 108: kind = 3; factor = 0.5; what = "diminished (half as long)"; break;
        default: return;
    }

    const auto ids = score.getSelectedArcs();
    const bool onlySelected = ! ids.empty();
    int touched = 0;

    // v1.33.4 (L15, part 2): the undo transaction - the state from before
    // the transform.
    beginEdit ("Transform the page");

    {
        const juce::ScopedLock l(dataLock);
        for (auto& a : curPage().arcs)
        {
            if (onlySelected
                && std::find (ids.begin(), ids.end(), a.id) == ids.end())
                continue;

            switch (kind)
            {
                case 0: a.transpose (semitones); break;
                case 1: a.invertPitch(); break;
                case 2: a.retrograde(); break;
                case 3: a.scaleTime (factor); break;
                default: break;
            }
            ++touched;
        }
        if (touched > 0)
        {
            markModelChanged(); // the voices re-anchor -> fade across it
    publishModelSnapshot();
            arcListDirty = true;
        }
    }

    if (touched == 0)
    {
        endEdit();
        flash ("Nothing to transform on this page");
        return;
    }

    endEdit();
    flash (juce::String (touched) + (touched == 1 ? " arc " : " arcs ") + what
           + (onlySelected ? " (the selection)" : ""));
    score.repaint();
    repaint();
}

//==============================================================================
// WP8: the geometric transforms of the drawn curve.
//
// The commands live here, the model's half in Source/Arc.h. The scope (the
// selection, a group or the whole page) is remembered by the app, so the
// user does not have to choose it again for every command.
void MainComponent::fillTransformMenu (juce::PopupMenu& m, int firstId)
{
    // --- the scope ------------------------------------------------------
    juce::PopupMenu scope;
    scope.addItem (firstId + transformScopeSelection, "The selection", true,
                   transformScope == TransformScope::selection);
    scope.addItem (firstId + transformScopePage, "The whole page", true,
                   transformScope == TransformScope::page);
    {
        juce::PopupMenu groups;
        const auto& gs = curPage().groups;
        int id = firstId + transformScopeGroupBase;
        for (const auto& g : gs)
            groups.addItem (id++, g.name, true,
                            transformScope == TransformScope::group
                                && transformGroupId == g.id);
        if (gs.empty()) groups.addItem (id, "No groups on this page", false);
        scope.addSubMenu ("A group", groups);
    }
    m.addSubMenu ("Apply to", scope);
    m.addSeparator();

    // --- the commands ---------------------------------------------------
    m.addItem (firstId + transformRotateLeft,   "Turn it left (15 degrees)");
    m.addItem (firstId + transformRotateRight,  "Turn it right (15 degrees)");
    m.addItem (firstId + transformMirrorTime,   "Mirror it in time");
    m.addItem (firstId + transformMirrorPitch,  "Mirror it in pitch");
    m.addSeparator();
    m.addItem (firstId + transformAlignStarts,  "Line the starts up");
    m.addItem (firstId + transformAlignEnds,    "Line the ends up");
    m.addItem (firstId + transformAlignPitch,   "Line the pitch centres up");
    m.addSeparator();
    m.addItem (firstId + transformStretchTime,  "Stretch it in time (x2)");
    m.addItem (firstId + transformCompressTime, "Compress it in time (x0.5)");
    m.addItem (firstId + transformStretchPitch, "Stretch it in pitch (an octave up)");
    m.addItem (firstId + transformCompressPitch, "Compress it in pitch (an octave down)");
    m.addSeparator();
    m.addItem (firstId + transformRepeatUp,     "Repeat it (two copies, an octave up)");
    m.addItem (firstId + transformRepeatSame,   "Repeat it (two copies, the same pitch)");
}

bool MainComponent::transformArcs (int op)
{
    // --- the scope items ------------------------------------------------
    // They change what the commands work on; they are not commands.
    if (op == transformScopeSelection)
    {
        transformScope = TransformScope::selection;
        transformGroupId = -1;
        flash ("The transforms work on the selection");
        return false;
    }
    if (op == transformScopePage)
    {
        transformScope = TransformScope::page;
        transformGroupId = -1;
        flash ("The transforms work on the whole page");
        return false;
    }
    if (op >= transformScopeGroupBase)
    {
        const int index = op - transformScopeGroupBase;
        juce::String name;
        {
            const juce::ScopedLock l (dataLock);
            const auto& gs = curPage().groups;
            if (index < 0 || index >= (int) gs.size()) return false;
            transformScope = TransformScope::group;
            transformGroupId = gs[(size_t) index].id;
            name = gs[(size_t) index].name;
        }
        flash ("The transforms work on the group " + name);
        return false;
    }

    // --- the command ----------------------------------------------------
    // The selection is read outside the lock: it is the editor's state, not
    // the model's.
    const auto selected = score.getSelectedArcs();

    bool changed = false;
    juce::String refusal;

    // v1.33.4 (L15, part 2): one transaction for the whole command, so the
    // undo stack gets one step for it.
    beginEdit ("Transform the drawing");
    {
        const juce::ScopedLock l (dataLock);
        auto& page = curPage();

        // the scope's arcs
        upic::ArcRefs arcs;
        if (transformScope == TransformScope::selection)
        {
            for (auto& a : page.arcs)
                if (std::find (selected.begin(), selected.end(), a.id) != selected.end())
                    arcs.push_back (&a);
        }
        else if (transformScope == TransformScope::group)
        {
            const upic::ArcGroup* g = nullptr;
            for (const auto& gg : page.groups)
                if (gg.id == transformGroupId) { g = &gg; break; }
            if (g != nullptr)
                for (auto& a : page.arcs)
                    if (std::find (g->arcIds.begin(), g->arcIds.end(), a.id) != g->arcIds.end())
                        arcs.push_back (&a);
        }
        else
        {
            for (auto& a : page.arcs) arcs.push_back (&a);
        }

        if (arcs.empty())
        {
            refusal = (transformScope == TransformScope::selection)
                        ? "Nothing to transform - select an arc first"
                        : "Nothing to transform on this page";
        }
        else
        {
            const auto frame = page.frame();
            const auto bounds = upic::arcBounds (arcs, frame);
            if (! bounds.valid)
            {
                refusal = "Nothing to transform";
            }
            else
            {
                // the points from before, so a command that changes nothing
                // does not become an undo step
                auto pointsOf = [] (const upic::ArcRefs& refs)
                {
                    std::vector<double> out;
                    for (const auto* a : refs)
                    {
                        if (a == nullptr) continue;
                        for (const auto& p : a->points) { out.push_back (p.t); out.push_back (p.freq); }
                    }
                    return out;
                };
                const auto before = pointsOf (arcs);
                bool addedCopies = false;

                switch (op)
                {
                    case transformRotateLeft:
                        upic::transformRotate (arcs, frame, bounds.centreX(), bounds.centreY(),
                                               15.0 * juce::MathConstants<double>::pi / 180.0);
                        break;
                    case transformRotateRight:
                        upic::transformRotate (arcs, frame, bounds.centreX(), bounds.centreY(),
                                               -15.0 * juce::MathConstants<double>::pi / 180.0);
                        break;
                    case transformMirrorTime:
                        upic::transformMirrorTime (arcs, frame, bounds.centreX());
                        break;
                    case transformMirrorPitch:
                        upic::transformMirrorPitch (arcs, frame, bounds.centreY());
                        break;
                    case transformAlignStarts:
                        upic::transformAlign (arcs, frame, 0);
                        break;
                    case transformAlignEnds:
                        upic::transformAlign (arcs, frame, 1);
                        break;
                    case transformAlignPitch:
                        upic::transformAlign (arcs, frame, 2);
                        break;
                    case transformStretchTime:
                        upic::transformScale (arcs, frame, bounds.centreX(), bounds.centreY(), 2.0, 1.0);
                        break;
                    case transformCompressTime:
                        upic::transformScale (arcs, frame, bounds.centreX(), bounds.centreY(), 0.5, 1.0);
                        break;
                    case transformStretchPitch:
                        upic::transformScale (arcs, frame, bounds.centreX(), bounds.centreY(), 1.0, 2.0);
                        break;
                    case transformCompressPitch:
                        upic::transformScale (arcs, frame, bounds.centreX(), bounds.centreY(), 1.0, 0.5);
                        break;
                    case transformRepeatUp:
                    case transformRepeatSame:
                    {
                        // the copies follow the scope in time: the first one
                        // starts where the scope ends
                        const double span = (bounds.x1 - bounds.x0) * frame.duration;
                        if (span <= 0.0)
                        {
                            refusal = "Nothing to repeat";
                            break;
                        }
                        if ((int) page.arcs.size() + (int) arcs.size() > upic::limits::kMaxArcsPerPage)
                        {
                            refusal = "The page is full - the repeat would not fit";
                            break;
                        }
                        const double dPitch = (op == transformRepeatUp) ? 12.0 : 0.0;
                        const auto copies = upic::transformRepeat (arcs, frame, span, dPitch,
                                                                  2, page.nextArcId);
                        if (copies.empty())
                        {
                            refusal = "Nothing to repeat";
                            break;
                        }
                        for (auto& c : copies) page.arcs.push_back (std::move (c));
                        page.nextArcId += (int) copies.size();
                        addedCopies = true;
                        break;
                    }
                    default:
                        refusal = "That transform does not exist";
                        break;
                }

                changed = addedCopies || (before != pointsOf (arcs));
            }
        }

        if (changed)
        {
            markModelChanged();   // the voices re-anchor -> fade across it
            publishModelSnapshot();
            arcListDirty = true;
        }
    }

    endEdit();

    if (! changed)
    {
        flash (refusal.isNotEmpty() ? refusal : juce::String ("Nothing changed"));
        return false;
    }

    flash (juce::String (transformScope == TransformScope::selection ? "The selection"
                         : transformScope == TransformScope::group ? "The group"
                                                                  : "The page")
           + " is transformed");
    score.repaint();
    repaint();
    return true;
}
