/*
    UPICuitous - the bottom panel layout engine (refactoring wave R1.2).

    The card engine (R1.1) took the toolbar. This one takes the panels below
    it: the height budget that the editors and the canvas share, the view bar
    row, the editor columns and their library/preset rows, the voice controls
    (a strip or a wrapped strip - the measured budget decides, not the
    window's shape), the tab strip, the arc list and the workspace's
    canvas area.

    It is deliberately free of JUCE, like CardLayoutEngine: the input is a
    specification in design units, the output is rectangles. MainComponent
    keeps every widget, every font measurement and every setBounds() call.

    The arithmetic is the arithmetic that used to sit inside
    MainComponent::resized(), expression for expression, so the layout is
    unchanged. The R1.2 characterization suite is the gate.
*/

#pragma once

#include "LayoutRect.h"

#include <vector>

namespace upic::layout
{
    /** One editor column: the bank manager row, the preset buttons, the editor. */
    struct EditorColumnLayout
    {
        Rect manager;
        Rect focusButton;
        bool focusButtonIconOnly = false;
        std::vector<Rect> buttons;
        // Snap mode: the preset row's own 3-dot and the buttons that are not
        // shown (indices into the ideals). In the ordinary layout these stay
        // empty and every button has a rect.
        Rect overflow;
        bool hasOverflow = false;
        std::vector<int> hiddenButtons;
        Rect editor;
    };

    /** The voice controls, in their strip, their wrapped strip or their
        column - the measured budget decides which one. */
    struct VoiceLayout
    {
        Rect label, assign, del, mute, dup, selectAll;
    };

    /** The row of view toggles under the toolbar. */
    struct TabStripLayout
    {
        Rect osc, sample, live, pm, bank;
        bool oscVisible = true, sampleVisible = true, liveVisible = true;
        bool pmVisible = false;
        // U9h: the bank tab is placed like PM's - it is shown only when its own
        // cell still fits what the higher-priority cells left, and it is the
        // first material tab the strip gives up when the row gets narrow.
        bool bankVisible = false;
        Rect scoreFocus;
        bool scoreFocusVisible = false;
        bool scoreFocusIconOnly = false;
        Rect hints, env, wave;
        bool hintsVisible = true, envVisible = true, waveVisible = true;
        Rect workspace;
        bool workspaceVisible = false;
        Rect arcList;
        bool arcListVisible = false;
        // Snap mode: the strip's own 3-dot, shown when a cell does not fit.
        Rect overflow;
        bool overflowVisible = false;
    };

    /** The measured widths (dp) of the tab strip's controls.
        P3: the shell measures every caption with the look and feel's role
        formulas (the look and feel knows the fonts); the engine only
        places the cells and hides the ones that do not fit. The widths are
        design units - the strip's scale multiplies them.
    */
    struct TabStripWidths
    {
        int osc = 64;
        int sample = 76;
        int live = 56;
        int pm = 64;
        int bank = 58;     // U9h: the additive bank's tab
        int hints = 56;
        int env = 46;
        int wave = 52;
        int workspace = 72;
        int arcList = 52;
        int close = 64;        // the focus button's own caption
        int closeIcon = 32;    // its icon-only fallback
        int overflow = 34;     // the strip's 3-dot (snap mode)
    };

    /** The voice controls' arrangement (P5).

        The strip is one row under the editors; the wrapped strip is the
        strip on two rows, for the window that is too narrow for one row of
        buttons at their minimum width. The voice controls always stay a
        bottom strip, never a column beside the editors.
    */
    enum class VoiceArrangement
    {
        strip,
        wrappedStrip
    };

    /** The arrangement the measured budget asks for (P5).

        The strip needs the label and the five buttons at their minimum
        width. The decision is a budget, not a comparison of the window's
        width and its height, so a square window does not flip between the
        two. A row that has not got the room for one strip row wraps onto
        two rather than turning the voice controls into a column.
    */
    VoiceArrangement voiceArrangementFor (int areaWidth, float scale);

    /** Everything the bottom layout needs besides the area and the scale. */
    struct BottomLayoutConstraints
    {
        Rect area;                       // the area left below the toolbar
        float scale = 1.0f;

        bool waveEditor = false;
        bool envelopeEditor = false;

        bool arcList = false;
        bool workspace = false;
        double workspaceSplit = 0.5;

        // The preset buttons' ideal widths (dp), one entry per button.
        std::vector<int> waveIdealsDp;
        std::vector<int> envelopeIdealsDp;

        // Snap mode: the preset rows keep their default widths and overflow
        // into their own 3-dots. `*UniformWidthDp` gives every button of a
        // row, the Focus button included, one common width.
        bool snap = false;
        int presetOverflowWidthDp = 34;
        int waveUniformWidthDp = 0;
        int envelopeUniformWidthDp = 0;

        // The tab strip's measured cell widths (dp) - P3.
        TabStripWidths tabWidths;
    };

    struct BottomLayoutResult
    {
        Rect viewBar;
        Rect voiceStrip;

        EditorColumnLayout waveEditor, envelopeEditor;
        VoiceLayout voice;
        TabStripLayout tabStrip;

        // P5: the voice controls' arrangement and whether the editors sit
        // side by side. The shell reads them to check its own rules.
        VoiceArrangement voiceArrangement = VoiceArrangement::strip;
        bool editorsSideBySide = false;

        Rect arcList;
        bool arcListVisible = false;
        // P5: whether the canvas can hold the arc list's panel at all. It
        // is a property of the canvas, so the shell knows it even when the
        // panel is closed.
        bool arcListFits = true;

        Rect canvas;                     // the score's area, or the workspace's
        Rect splitter;
        bool splitterVisible = false;
    };

    /** The library rows and the preset row of one editor column. */
    EditorColumnLayout layoutEditorColumn (const Rect& column, float scale,
                                           const std::vector<int>& idealWidthsDp,
                                           bool hasFocusButton = true,
                                           bool snap = false,
                                           int overflowWidthDp = 34,
                                           int uniformButtonWidthDp = 0);

    /** The view toggles of the tab strip, left to right. The widths are the
        measured ones (P3): a cell that does not fit is hidden, not
        clipped, and the order of the hiding is the priority order (the
        focus button is never hidden, then the material tabs, then the view
        toggles, then the workspace and the arc list).

        Snap mode: every cell keeps its measured width. When any cell does
        not fit, the strip reserves its own 3-dot cell and hides the low
        priority cells behind it (the same order). The 3-dot is listed in
        `overflow` / `overflowVisible`; the focus button is still never
        hidden.
    */
    TabStripLayout layoutTabStrip (const Rect& row, float scale,
                                   const TabStripWidths& widths,
                                   bool snap = false);

    /** The whole bottom half: editors, voice, tab strip, arc list, canvas. */
    BottomLayoutResult layoutBottom (const BottomLayoutConstraints& constraints);
}
