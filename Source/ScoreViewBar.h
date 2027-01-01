#pragma once
#include <JuceHeader.h>
#include <algorithm>
#include <array>
#include "TextTheme.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "UiMetrics.h"   // P3: the width roles the layout and the paint share
#include "UpicLookAndFeel.h"   // P3: the look and feel owns the measurement
#include "CardLayoutEngine.h"  // the snap-UI row overflow solver

//==============================================================================
// F6 (2026-11-17): the score's view bar.
//
// The bar carries the view commands (zoom in / out, fit the page, fit the
// selection, reset the zoom), the Fine drawing toggle, the live readout of
// the cursor's position (time in ms, frequency in Hz) and the numeric edit
// fields for the selected point.
//
// It lays itself out: when the row is narrow the optional parts go (the
// numeric fields first, then the fit commands), and the zoom commands and
// the readout always stay. The bar never overlaps the canvas - it has its
// own row (the layout is a pure tiling).
class ScoreViewBar : public juce::Component
{
public:
    ScoreViewBar()
    {
        setName ("viewBar");

        for (auto* b : { &zoomInBtn, &zoomOutBtn, &fitBtn, &fitSelBtn,
                         &resetBtn, &fineBtn })
            addAndMakeVisible (b);

        // The snap-UI 3-dot: the commands that do not fit move here instead
        // of being squeezed or hidden without a way back.
        moreBtn.setName ("viewOverflowBtn");
        moreBtn.setTooltip ("Show the view commands that do not fit this window");
        moreBtn.onClick = [this] { showMoreMenu(); };
        addChildComponent (moreBtn);

        zoomInBtn.setTooltip  ("Zoom in (the view's centre stays)");
        zoomOutBtn.setTooltip ("Zoom out (the view's centre stays)");
        fitBtn.setTooltip     ("Fit the whole page");
        fitSelBtn.setTooltip  ("Fit the selection");
        resetBtn.setTooltip   ("Back to 1x (the view's centre stays)");
        fineBtn.setTooltip    ("Fine drawing: the stroke is not simplified");
        fineBtn.setClickingTogglesState (true);

        // the buttons call the callbacks the app sets
        zoomInBtn.onClick  = [this] { if (onZoomIn)  onZoomIn(); };
        zoomOutBtn.onClick = [this] { if (onZoomOut) onZoomOut(); };
        fitBtn.onClick     = [this] { if (onFit)     onFit(); };
        fitSelBtn.onClick  = [this] { if (onFitSel)  onFitSel(); };
        resetBtn.onClick   = [this] { if (onReset)   onReset(); };
        fineBtn.onClick    = [this] { if (onFineToggle) onFineToggle(); };

        addAndMakeVisible (readoutLab);
        readoutLab.setJustificationType (juce::Justification::centredLeft);
        readoutLab.setColour (juce::Label::textColourId, juce::Colour (upic::text_theme::look().strong));
        readoutLab.setText ("t 0.0 ms    f 0.0 Hz", juce::dontSendNotification);

        addAndMakeVisible (timeLab);
        addAndMakeVisible (freqLab);
        addAndMakeVisible (timeEdit);
        addAndMakeVisible (freqEdit);
        timeLab.setText ("t", juce::dontSendNotification);
        freqLab.setText ("f", juce::dontSendNotification);
        for (auto* l : { &timeLab, &freqLab })
        {
            l->setJustificationType (juce::Justification::centredRight);
            l->setColour (juce::Label::textColourId, juce::Colour (upic::text_theme::look().secondary));
        }
        for (auto* e : { &timeEdit, &freqEdit })
        {
            e->setTextToShowWhenEmpty ("-", juce::Colour (upic::text_theme::look().dim));
            e->setEnabled (false);
        }
        timeEdit.setTooltip ("The selected point's time (ms) - Enter writes it");
        freqEdit.setTooltip ("The selected point's frequency (Hz) - Enter writes it");
        timeEdit.onReturnKey = [this] { commitTime(); };
        timeEdit.onFocusLost = [this] { commitTime(); };
        freqEdit.onReturnKey = [this] { commitFreq(); };
        freqEdit.onFocusLost = [this] { commitFreq(); };

        setLayoutScale (1.0f);
    }

    juce::TextButton zoomInBtn { "Zoom +" }, zoomOutBtn { "Zoom -" },
                      fitBtn { "Fit" }, fitSelBtn { "Fit sel" },
                      resetBtn { "Reset" }, fineBtn { "Fine" };
    juce::TextButton moreBtn { "More" };
    juce::Label readoutLab;
    juce::TextEditor timeEdit, freqEdit;

    // the callbacks (the app owns the score)
    std::function<void()> onZoomIn, onZoomOut, onFit, onFitSel, onReset, onFineToggle;
    std::function<void(double seconds)> onTimeEdit;
    std::function<void(double hz)> onFreqEdit;

    // The layout's scale factor: the bar's controls shrink with the
    // window, like every other control in the toolbar.
    void setLayoutScale (float sc)
    {
        layoutScale = juce::jlimit (0.55f, 1.6f, sc);
        // the bar's type is the app's, scaled with the bar; the floor under
        // it is the bar's own.
        const auto& bold = upic::type_theme::look().smallBold;
        const auto& plain = upic::type_theme::look().small;
        const float f = juce::jmax (9.0f, bold.size * layoutScale);
        const auto boldStep = upic::type_theme::scaled (bold, f);
        const auto plainStep = upic::type_theme::scaled (plain, f);
        readoutLab.setFont (upic::type_theme::font (boldStep));
        for (auto* l : { &timeLab, &freqLab })
            l->setFont (upic::type_theme::font (boldStep));
        for (auto* e : { &timeEdit, &freqEdit })
            e->setFont (upic::type_theme::font (plainStep));
        resized();
    }

    // The snap-UI mode: the buttons keep their default widths and the ones
    // that do not fit move to the 3-dot instead of being squeezed.
    void setSnapMode (bool on)
    {
        if (snapMode == on) return;
        snapMode = on;
        resized();
    }

    // the live readout (time in ms, frequency in Hz), and - U10 - the label
    // the next stroke is drawn under
    void setReadout (double tSec, double fHz)
    {
        lastReadoutT = tSec;
        lastReadoutF = fHz;
        renderReadout();
    }

    // U10: the material in words, in the one sentence the printed listing uses
    // (upic::materialLabel). It rides on the readout rather than on a card so
    // the label-before-drawing costs the top band no extra row.
    void setPendingMaterial (const juce::String& m)
    {
        if (pendingMaterial == m) return;
        pendingMaterial = m;
        renderReadout();
    }

    // the numeric fields follow the selection
    void setPointFields (bool hasPoint, double tSec, double fHz)
    {
        timeEdit.setEnabled (hasPoint);
        freqEdit.setEnabled (hasPoint);
        if (! hasPoint)
        {
            displayedTime.clear();
            timeEdit.setText ("", juce::dontSendNotification);
            freqEdit.setText ("", juce::dontSendNotification);
            return;
        }
        if (! timeEdit.hasKeyboardFocus (true))
        {
            displayedTime = juce::String (tSec * 1000.0, 1);
            timeEdit.setText (displayedTime, juce::dontSendNotification);
        }
        if (! freqEdit.hasKeyboardFocus (true))
            freqEdit.setText (juce::String (fHz, 1), juce::dontSendNotification);
    }

    void setFineState (bool on)
    {
        fineBtn.setToggleState (on, juce::dontSendNotification);
    }

    void resized() override
    {
        auto r = getLocalBounds().reduced (2);
        const float sc = layoutScale;
        const int gap = juce::jmax (1, (int) std::lround (3.0f * sc));
        if (! snapMode)
        {
            moreBtn.setVisible (false);
            snapHiddenButtons.clear();
        }

        // P3: the bar's buttons are measured with the app's role formula
        // (the look and feel owns it), so a caption is never narrower than
        // the room its own text needs. The measurement is in design units -
        // the bar's scale multiplies it, like every other control.
        const int zoomW = scaledWidth (zoomInBtn);
        const int zoomOutW = scaledWidth (zoomOutBtn);
        const int fitW = scaledWidth (fitBtn);
        const int fitSelW = scaledWidth (fitSelBtn);
        const int resetW = scaledWidth (resetBtn);
        const int fineW = scaledWidth (fineBtn);
        const int fieldW = (int) std::lround (62.0f * sc);
        const int labW = (int) std::lround (9.0f * sc);
        const int readoutMin = (int) std::lround (140.0f * sc);

        if (snapMode)
        {
            const int fieldsW = 2 * (labW + fieldW) + 2 * gap;
            const int moreW = (int) std::lround (34.0f * sc);
            juce::Rectangle<int> fieldsArea;
            const bool fieldsSnap = r.getWidth() >= fieldsW + moreW + 2 * gap;
            if (fieldsSnap)
            {
                fieldsArea = r.removeFromRight (fieldsW);
                r.removeFromRight (gap);
            }
            timeLab.setVisible (fieldsSnap);
            freqLab.setVisible (fieldsSnap);
            timeEdit.setVisible (fieldsSnap);
            freqEdit.setVisible (fieldsSnap);
            if (fieldsSnap)
            {
                auto right = fieldsArea;
                timeLab.setBounds (right.removeFromLeft (labW).reduced (0, 2));
                timeEdit.setBounds (right.removeFromLeft (fieldW).reduced (1));
                freqLab.setBounds (right.removeFromLeft (labW).reduced (0, 2));
                freqEdit.setBounds (right.removeFromLeft (fieldW).reduced (1));
            }

            std::array<juce::TextButton*, 6> btns { &zoomInBtn, &zoomOutBtn,
                                                    &fitBtn, &fitSelBtn,
                                                    &resetBtn, &fineBtn };
            const std::vector<int> widths { zoomW, zoomOutW, fitW, fitSelW,
                                            resetW, fineW };
            const auto sol = upic::layout::solveRowOverflow (
                r.getWidth(), widths, gap, moreW);

            snapHiddenButtons.clear();
            int x = r.getX();
            for (int i = 0; i < (int) btns.size(); ++i)
            {
                const bool visible = std::find (sol.visible.begin(), sol.visible.end(), i)
                                     != sol.visible.end();
                btns[(size_t) i]->setVisible (visible);
                if (visible)
                {
                    btns[(size_t) i]->setBounds (x, r.getY() + 1,
                                                 widths[(size_t) i],
                                                 juce::jmax (1, r.getHeight() - 2));
                    x += widths[(size_t) i] + gap;
                }
                else
                {
                    snapHiddenButtons.push_back (btns[(size_t) i]);
                }
            }

            moreBtn.setVisible (! snapHiddenButtons.empty());
            if (! snapHiddenButtons.empty())
            {
                moreBtn.setBounds (x, r.getY() + 1, moreW,
                                   juce::jmax (1, r.getHeight() - 2));
                x += moreW + gap;
            }

            auto readout = r.withLeft (juce::jmin (x, r.getRight()));
            readoutLab.setBounds (readout.reduced (1, 2));
            readoutLab.setVisible (readout.getWidth() > 4);
            return;
        }

        const int fitsW = fitW + fitSelW + resetW + fineW + 4 * gap;
        const int fieldsW = 2 * (labW + fieldW) + 2 * gap;
        const int zoomBothW = zoomW + zoomOutW + 2 * gap;

        const bool showFits = r.getWidth() >= zoomBothW + fitsW + readoutMin;
        const bool showFields = r.getWidth() >= zoomBothW
                                 + (showFits ? fitsW : 0) + readoutMin + fieldsW;

        auto place = [&] (juce::Component& c, int w)
        {
            const int take = juce::jmin (w, r.getWidth());
            c.setBounds (r.removeFromLeft (take).reduced (1));
            r.removeFromLeft (gap);
        };

        place (zoomInBtn, zoomW);
        place (zoomOutBtn, zoomOutW);

        fitBtn.setVisible (showFits);
        fitSelBtn.setVisible (showFits);
        resetBtn.setVisible (showFits);
        fineBtn.setVisible (showFits);
        if (showFits)
        {
            place (fitBtn, fitW);
            place (fitSelBtn, fitSelW);
            place (resetBtn, resetW);
            place (fineBtn, fineW);
        }

        timeLab.setVisible (showFields);
        freqLab.setVisible (showFields);
        timeEdit.setVisible (showFields);
        freqEdit.setVisible (showFields);
        if (showFields)
        {
            // the fields are at the right end, the readout takes the rest
            auto right = r.removeFromRight (fieldsW);
            timeLab.setBounds (right.removeFromLeft (labW).reduced (0, 2));
            timeEdit.setBounds (right.removeFromLeft (fieldW).reduced (1));
            freqLab.setBounds (right.removeFromLeft (labW).reduced (0, 2));
            freqEdit.setBounds (right.removeFromLeft (fieldW).reduced (1));
        }

        readoutLab.setBounds (r.reduced (1, 2));
    }

private:
    void renderReadout()
    {
        readoutLab.setText ("t " + juce::String (lastReadoutT * 1000.0, 1) + " ms    f "
                            + juce::String (lastReadoutF, 1) + " Hz"
                            + (pendingMaterial.isEmpty() ? juce::String()
                                                         : "    " + pendingMaterial),
                            juce::dontSendNotification);
    }

    double lastReadoutT = 0.0, lastReadoutF = 0.0;
    juce::String pendingMaterial;   // U10: the label the next stroke is under

    juce::Label timeLab, freqLab;
    float layoutScale = 1.0f;
    bool snapMode = false;
    std::vector<juce::TextButton*> snapHiddenButtons;

    void showMoreMenu()
    {
        if (snapHiddenButtons.empty())
            return;

        juce::PopupMenu m;
        for (size_t i = 0; i < snapHiddenButtons.size(); ++i)
        {
            auto* b = snapHiddenButtons[i];
            m.addItem ((int) i + 1, b->getButtonText(), true,
                       b->getClickingTogglesState() && b->getToggleState());
        }

        juce::Component::SafePointer<ScoreViewBar> sp (this);
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moreBtn),
            [sp] (int r)
            {
                if (sp == nullptr || r == 0) return;
                if (r >= 1 && r <= (int) sp->snapHiddenButtons.size())
                    sp->snapHiddenButtons[(size_t) (r - 1)]->triggerClick();
            });
    }

    /** The width a button needs for its whole caption, in design units.
        P3: the app's look and feel owns the measurement (the role
        formula), so the bar's buttons are measured the same way as the
        rest of the app's controls.
    */
    int designWidthFor (juce::TextButton& b)
    {
        if (auto* laf = dynamic_cast<upic::UpicLookAndFeel*> (&getLookAndFeel()))
            return laf->designWidthFor (&b, b.getButtonText());

        // the bar outside the app's look and feel (a test's own bar): the
        // shared role table still owns the terms.
        namespace wr = upic::ui_metrics::width_roles;
        const auto font = getLookAndFeel().getTextButtonFont (b, b.getHeight());
        const int textW = juce::GlyphArrangement::getStringWidthInt (font, b.getButtonText());
        return upic::ui_metrics::roleWidth (textW, 0, wr::textButton, wr::buttonIconGap);
    }

    /** The measured width, in the bar's own scale. */
    int scaledWidth (juce::TextButton& b)
    {
        return (int) std::lround ((double) designWidthFor (b) * (double) layoutScale);
    }

    // A formatted value loses sub-millisecond precision. Only forward an edit once,
    // even when Return is followed by focus loss before the next refresh.
    juce::String displayedTime;
    void commitTime()
    {
        if (onTimeEdit == nullptr) return;
        const juce::String text = timeEdit.getText().trim();
        if (text.isEmpty() || text == displayedTime) return;
        displayedTime = text;
        onTimeEdit (text.getDoubleValue() / 1000.0);
    }

    void commitFreq()
    {
        if (onFreqEdit == nullptr) return;
        const juce::String text = freqEdit.getText().trim();
        if (! text.isEmpty())
            onFreqEdit (text.getDoubleValue());
    }
};
