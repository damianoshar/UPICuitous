#pragma once
#include <JuceHeader.h>
#include "LibraryManager.h"
#include "UpicModel.h"
#include "OverlayCard.h"
#include "CardTheme.h"
#include "CanvasTheme.h"
#include "CurvePlot.h"
#include "ListTheme.h"
#include "ControlTheme.h"
#include "PlotTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own
#include "UiMetrics.h"
#include "SurfaceTheme.h"     // P10: the surface roles' whole styles
#include "UpicButtonIcons.h"  // P10: the named surface roles

//==============================================================================
// WP2: the amplitude conversion-table bank editor.
//
// The New UPIC separated the SHAPE of a sound's amplitude (the envelope) from
// the MAPPING applied to it. This overlay is the bank of those mappings: a
// list of transfer curves (envelope output 0..1 -> gain 0..1), a canvas for
// drawing one, the historical starting points (linear, square, compress,
// expand, S), and the commands (New, Duplicate, Rename, Delete, Use on the
// selection).
//
// It is an in-app overlay for the same reason the frequency-table editor is:
// Android has no closable dialog windows. Edits are committed on mouse-up,
// so the host applies one undo transaction per gesture.
//==============================================================================
class AmpTableEditor : public juce::Component
{
    // The suites drive the editor through this friend; its definition lives
    // with the tests (Source/SelfTests/SelfTestAccess.h).
    friend struct SelfTestAccess;

public:
    std::function<void (int index)> onSelectIndex;
    std::function<void (int index, const std::vector<upic::EnvPoint>&)> onCurve;
    std::function<void (int index, const juce::String&)> onRename;
    std::function<void()> onNew, onDuplicate, onDelete, onClose;
    std::function<void (int index)> onAssign;

    // WP7: the panel's own piece-bank commands stay here. The shared
    // manager is only the Piece/User bridge, so it hides its duplicate
    // New/Dup/Rename/Delete/Unique buttons.
    LibraryManager library { "amp" };

    AmpTableEditor()
    {
        setName ("ampTableEd");
        // P10: this shell is a card.
        upic::buttonIcons::declareSurfaceRole (*this,
            upic::ui_metrics::surface_roles::card);
        setWantsKeyboardFocus (true);

        for (auto* b : { &newBtn, &dupBtn, &delBtn, &renameBtn, &assignBtn, &closeBtn })
        {
            b->setColour (juce::TextButton::buttonColourId,
                          juce::Colour (upic::control_theme::look().buttonFace));
            addAndMakeVisible (b);
        }
        newBtn.setName ("atNewBtn");       dupBtn.setName ("atDupBtn");
        delBtn.setName ("atDelBtn");       renameBtn.setName ("atRenameBtn");
        assignBtn.setName ("atAssignBtn"); closeBtn.setName ("atCloseBtn");

        newBtn.setTooltip ("Add a table to the bank");
        dupBtn.setTooltip ("Copy the selected table");
        delBtn.setTooltip ("Delete the selected table (refused while arcs use it)");
        renameBtn.setTooltip ("Rename the selected table");
        assignBtn.setTooltip ("Give the selected arcs this amplitude table");
        closeBtn.setTooltip ("Close the amplitude tables");

        newBtn.onClick = [this] { if (onNew) onNew(); };
        dupBtn.onClick = [this] { if (onDuplicate) onDuplicate(); };
        delBtn.onClick = [this] { if (onDelete) onDelete(); };
        renameBtn.onClick = [this]
        {
            if (onRename) onRename (sel, nameEd.getText().trim());
        };
        assignBtn.onClick = [this] { if (onAssign) onAssign (sel); };
        closeBtn.onClick = [this] { close(); };

        nameEd.setName ("atNameEd");
        nameEd.setTooltip ("The table's name");
        nameEd.onReturnKey = [this] { if (renameBtn.isEnabled()) renameBtn.triggerClick(); };
        addAndMakeVisible (nameEd);

        const int presets[] = { upic::ampLinear, upic::ampSquare, upic::ampCompress,
                                upic::ampExpand, upic::ampS };
        for (int i = 0; i < 5; ++i)
        {
            presetBtn[i].setButtonText (upic::ampPresetName (presets[i]));
            presetBtn[i].setName ("atPreset" + juce::String (i));
            presetBtn[i].setColour (juce::TextButton::buttonColourId,
                                    juce::Colour (upic::control_theme::look().buttonFace));
            presetBtn[i].setTooltip ("Start from the " + juce::String (upic::ampPresetName (presets[i]))
                                     + " curve");
            presetBtn[i].onClick = [this, p = presets[i]]
            {
                std::vector<upic::EnvPoint> pts;
                upic::ampPresetPoints (p, pts);
                commitCurve (pts);
            };
            addAndMakeVisible (presetBtn[i]);
        }

        // WP7: the source switch, the user-library selector and the
        // Publish/Import/Folder commands live in the shared manager. The
        // panel keeps its own piece-bank list and commands.
        addAndMakeVisible (library);
        library.setPieceCommandsVisible (false);
        library.setSelector (libraryBox);
        // U11: the bank list has no caption of its own inside the manager.
        libraryBox.setTooltip ("Amp table in this piece\nthe amplitude table to load");

        setVisible (false);
    }

    //--------------------------------------------------------------------------
    void open (const std::vector<upic::Envelope>& tableBank,
               const std::vector<int>& tableUses, int index)
    {
        setBank (tableBank, tableUses, index);
        setVisible (true);
        toFront (true);
        grabKeyboardFocus();
        repaint();
    }

    void setBank (const std::vector<upic::Envelope>& tableBank,
                  const std::vector<int>& tableUses, int index)
    {
        bank = tableBank;
        uses = tableUses;
        sel = bank.empty() ? -1 : juce::jlimit (0, (int) bank.size() - 1, index);
        if (sel >= 0) nameEd.setText (bank[(size_t) sel].name, false);
        const bool canEdit = sel >= 0;
        for (auto* b : { &dupBtn, &delBtn, &renameBtn, &assignBtn }) b->setEnabled (canEdit);
        nameEd.setEnabled (canEdit);
        for (auto& b : presetBtn) b.setEnabled (canEdit);
        delBtn.setEnabled (canEdit && sel >= 0 && sel < (int) uses.size() && uses[(size_t) sel] == 0);
        repaint();
    }

    int selectedIndex() const { return sel; }
    bool isOpen() const { return isVisible(); }

    void close()
    {
        dragging = false;
        dragPts.clear();
        setVisible (false);
        if (onClose) onClose();
    }

    //--------------------------------------------------------------------------
    juce::Rectangle<int> cardRect() const
    {
        // R5.11: the card's rectangle is the overlay shell's rule.
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::AmpTables,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }

    // The bank column: the list, then the New / Dup / Del row under it.
    juce::Rectangle<int> listColumn() const
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        inner.removeFromTop (libraryH);
        inner.removeFromBottom (bottomH);
        return inner.removeFromLeft (listW);
    }

    // The rows' area: the column without the button row under it, so a row
    // never paints under the buttons.
    juce::Rectangle<int> listRect() const
    {
        auto l = listColumn();
        l.removeFromBottom (listButtonH + 4);
        return l;
    }

    juce::Rectangle<float> plotRect() const
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        inner.removeFromTop (libraryH);
        inner.removeFromBottom (bottomH);
        inner.removeFromLeft (listW + upic::ui_metrics::listDetailGutter);
        inner.removeFromBottom (presetBarHeight());
        return inner.toFloat();
    }

    // P4: the five presets fit one 40 dp row (five captions and four gaps);
    // below it the bank's detail column wraps them onto two rows.
    static constexpr int presetOneRowWidth = 5 * 40 + 4 * upic::ui_metrics::inlineGap;

    bool presetBarWraps() const
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX,
                                         upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        inner.removeFromTop (libraryH);
        inner.removeFromBottom (bottomH);
        inner.removeFromLeft (listW + upic::ui_metrics::listDetailGutter);
        return inner.getWidth() < presetOneRowWidth;
    }

    int presetBarHeight() const
    {
        return presetBarWraps() ? 2 * presetH + upic::ui_metrics::rowGap : presetH;
    }

    //--------------------------------------------------------------------------
    void paint (juce::Graphics& g) override
    {
        // R5.12: the card's frame is the theme's frame.
        // P10: the card's surface and title step are its role's style.
        const auto& cardStyle = upic::surface_theme::styleFor (
            upic::ui_metrics::surface_roles::card);
        g.fillAll (juce::Colour (upic::card_theme::look().backdrop));
        auto card = cardRect();
        g.setColour (juce::Colour (cardStyle.colour));
        g.fillRoundedRectangle (card.toFloat(), upic::card_theme::look().radius);
        g.setColour (juce::Colour (upic::card_theme::look().border));
        g.drawRoundedRectangle (card.toFloat().reduced (upic::card_theme::look().borderInset),
                                upic::card_theme::look().radius, upic::card_theme::look().borderWidth);

        g.setFont (upic::type_theme::font (cardStyle.type));
        g.setColour (juce::Colour (upic::card_theme::look().title));
        g.drawText ("Amplitude tables", card.reduced (18, 0).removeFromTop (titleH),
                    juce::Justification::centredLeft);

        // --- the bank list ---
        auto list = listRect();
        g.setColour (juce::Colour (upic::list_theme::look().fill));
        g.fillRect (list);
        g.setColour (juce::Colour (upic::list_theme::look().border));
        g.drawRect (list, upic::list_theme::look().borderWidth);
        for (int i = 0; i < (int) bank.size(); ++i)
        {
            auto row = juce::Rectangle<int> (list.getX() + 2, list.getY() + 2 + i * rowH,
                                             list.getWidth() - 4, rowH);
            if (! list.contains (row)) break;
            if (i == sel)
            {
                g.setColour (juce::Colour (upic::list_theme::look().selectedRow));
                g.fillRect (row);
            }
            g.setColour (bank[(size_t) i].colour);
            g.fillRect (row.removeFromLeft (10).reduced (2, 5));
            g.setColour (juce::Colour (upic::text_theme::look().row));
            g.setFont (upic::type_theme::font (upic::type_theme::look().body));
            const juce::String u = (i < (int) uses.size() && uses[(size_t) i] > 0)
                                       ? "  (" + juce::String (uses[(size_t) i]) + ")"
                                       : juce::String();
            g.drawText (bank[(size_t) i].name + u, row.reduced (6, 0),
                        juce::Justification::centredLeft, true);
        }

        // --- the transfer curve ---
        const auto plot = plotRect();
        g.setColour (juce::Colour (upic::canvas_theme::look().overlay.fill));
        g.fillRect (plot);
        g.setColour (juce::Colour (upic::plot_theme::look().gridLine));
        for (int q = 1; q < 4; ++q)
        {
            const float x = upic::curve_plot::xFor (curvePlot(), (float) q / 4.0f);
            const float y = plot.getY() + plot.getHeight() * (float) q / 4.0f;
            g.drawVerticalLine ((int) x, plot.getY(), plot.getBottom());
            g.drawHorizontalLine ((int) y, plot.getX(), plot.getRight());
        }
        g.setColour (juce::Colour (upic::canvas_theme::look().overlay.border));
        g.drawRect (plot, upic::canvas_theme::look().borderWidth);

        // the identity diagonal (what "no table" means)
        g.setColour (juce::Colour (upic::plot_theme::look().diagonal));
        g.drawLine (plot.getX(), plot.getBottom(), plot.getRight(), plot.getY(), 1.0f);

        // the curve: from the selected table, or the drag preview
        const std::vector<upic::EnvPoint>* pts = nullptr;
        if (dragging) pts = &dragPts;
        else if (sel >= 0 && sel < (int) bank.size()) pts = &bank[(size_t) sel].points;
        if (pts != nullptr && pts->size() >= 2)
        {
            juce::Path path;
            path.startNewSubPath (xFor ((*pts)[0].x), yFor ((*pts)[0].y));
            for (size_t i = 1; i < pts->size(); ++i)
                path.lineTo (xFor ((*pts)[i].x), yFor ((*pts)[i].y));
            g.setColour (juce::Colour (upic::plot_theme::look().curve));
            g.strokePath (path, juce::PathStrokeType (2.0f));
        }

        g.setColour (juce::Colour (upic::text_theme::look().muted));
        g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
        g.drawText ("envelope output ->", juce::Rectangle<float> (plot.getX(),
                                                                  plot.getBottom() + 2.0f,
                                                                  plot.getWidth() * 0.5f, 12.0f),
                    juce::Justification::centredLeft);
        g.drawText ("gain", juce::Rectangle<float> (plot.getX() - 40.0f, plot.getY(),
                                                    38.0f, 12.0f),
                    juce::Justification::centredRight);
    }

    void resized() override
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        library.setBounds (inner.removeFromTop (libraryH).reduced (0, 2));
        auto bottom = inner.removeFromBottom (bottomH).reduced (0, 4);
        inner.removeFromLeft (listW + upic::ui_metrics::listDetailGutter);

        // The New / Duplicate / Delete row sits at the BOTTOM of the bank
        // column, so it stays put however many tables the bank has. It used
        // to follow the last row, and `setBank()` only repaints: after New
        // the fresh row was painted where the buttons were.
        auto listBtns = listColumn().removeFromBottom (listButtonH);
        newBtn.setBounds (listBtns.removeFromLeft (58));
        listBtns.removeFromLeft (4);
        dupBtn.setBounds (listBtns.removeFromLeft (78));
        listBtns.removeFromLeft (4);
        delBtn.setBounds (listBtns.removeFromLeft (52));

        // bottom row: rename field + command, close at the right
        closeBtn.setBounds (bottom.removeFromRight (upic::ui_metrics::closeButton));
        bottom.removeFromRight (upic::ui_metrics::sectionGap);
        renameBtn.setBounds (bottom.removeFromRight (upic::ui_metrics::closeButton));
        nameEd.setBounds (bottom.removeFromLeft (juce::jmin (200, bottom.getWidth() - 80)));

        auto presetsBar = inner.removeFromBottom (presetBarHeight());
        if (! presetBarWraps())
        {
            auto presets = presetsBar.reduced (0, 4);
            int w = juce::jmax (40, presets.getWidth() / 5 - 4);
            for (auto& b : presetBtn)
            {
                b.setBounds (presets.removeFromLeft (w));
                presets.removeFromLeft (upic::ui_metrics::inlineGap);
            }
        }
        else
        {
            // P4: below the measured row width the presets wrap onto two rows
            // rather than leave the last ones outside the card.
            auto row1 = presetsBar.removeFromTop (presetH).reduced (0, 4);
            const int w1 = juce::jmax (upic::ui_metrics::actionButtonMin,
                                       (row1.getWidth() - 2 * upic::ui_metrics::inlineGap) / 3);
            for (int i = 0; i < 3; ++i)
            {
                presetBtn[i].setBounds (row1.removeFromLeft (w1));
                row1.removeFromLeft (upic::ui_metrics::inlineGap);
            }
            presetsBar.removeFromTop (upic::ui_metrics::rowGap);
            auto row2 = presetsBar.removeFromTop (presetH).reduced (0, 4);
            const int w2 = juce::jmax (upic::ui_metrics::actionButtonMin,
                                       (row2.getWidth() - upic::ui_metrics::inlineGap) / 2);
            for (int i = 3; i < 5; ++i)
            {
                presetBtn[i].setBounds (row2.removeFromLeft (w2));
                row2.removeFromLeft (upic::ui_metrics::inlineGap);
            }
        }
        assignBtn.setBounds (inner.removeFromBottom (upic::ui_metrics::controlRow)
                                  .removeFromRight (150));
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! cardRect().contains (e.getPosition()))
        {
            close();
            return;
        }
        auto list = listRect();
        if (list.contains (e.getPosition()))
        {
            const int i = (e.getPosition().y - list.getY() - 2) / rowH;
            if (i >= 0 && i < (int) bank.size())
            {
                sel = i;
                nameEd.setText (bank[(size_t) i].name, false);
                library.selectAsset (bank[(size_t) i].id);
                if (onSelectIndex) onSelectIndex (sel);
                const bool canEdit = true;
                for (auto* b : { &dupBtn, &delBtn, &renameBtn, &assignBtn }) b->setEnabled (canEdit);
                nameEd.setEnabled (canEdit);
                for (auto& b : presetBtn) b.setEnabled (canEdit);
                delBtn.setEnabled (sel < (int) uses.size() && uses[(size_t) sel] == 0);
                repaint();
            }
            return;
        }
        if (! plotRect().contains (e.position)) return;

        dragging = true;
        dragPts.clear();
        dragPts.push_back (pointAt (e.position));
        repaint();
    }

    void mouseDrag (const juce::MouseEvent& e) override
    {
        if (! dragging) return;
        const auto pt = pointAt (e.position);
        // A transfer curve is drawn left to right: ignore a backward sweep
        // instead of appending an unsorted point (the table lookup assumes
        // x is ordered).
        if (pt.x > dragPts.back().x
            && upic::curve_plot::shouldAppend (curvePlot(), dragPts.back().x, pt.x))
            dragPts.push_back (pt);
        repaint();
    }

    void mouseUp (const juce::MouseEvent&) override
    {
        if (! dragging) return;
        dragging = false;
        if (dragPts.size() >= 2)
            commitCurve (dragPts);
        dragPts.clear();
        repaint();
    }

    bool keyPressed (const juce::KeyPress& k) override
    {
        if (k.getKeyCode() == juce::KeyPress::escapeKey)
        {
            close();
            return true;
        }
        return false;
    }

private:
    static constexpr int titleH = upic::ui_metrics::panelTitle;
    static constexpr int libraryH = upic::ui_metrics::listButton;
    static constexpr int bottomH = upic::ui_metrics::actionRow;
    static constexpr int presetH = upic::ui_metrics::presetRow;
    static constexpr int listW = upic::ui_metrics::listWidth;
    static constexpr int rowH = upic::ui_metrics::listRow;
    static constexpr int listButtonH = upic::ui_metrics::listButton;

    upic::curve_plot::Plot curvePlot() const
    {
        const auto r = plotRect();
        return { r.getX(), r.getY(), r.getWidth(), r.getHeight() };
    }

    upic::EnvPoint pointAt (juce::Point<float> p) const
    {
        const auto plot = curvePlot();
        upic::EnvPoint pt;
        pt.x = upic::curve_plot::normX (plot, p.x);
        pt.y = upic::curve_plot::normY (plot, p.y);
        return pt;
    }

    float xFor (float x) const
    {
        return upic::curve_plot::xFor (curvePlot(), x);
    }

    float yFor (float y) const
    {
        return upic::curve_plot::yFor (curvePlot(), y);
    }

    void commitCurve (const std::vector<upic::EnvPoint>& pts)
    {
        if (sel < 0 || sel >= (int) bank.size()) return;
        const auto full = upic::fullDomainTableCurve (pts);
        if (full.size() < 2) return;
        if (onCurve) onCurve (sel, full);
        bank[(size_t) sel].points = full;
        repaint();
    }

    std::vector<upic::Envelope> bank;
    std::vector<int> uses;
    int sel = -1;
    std::vector<upic::EnvPoint> dragPts;
    bool dragging = false;

    juce::TextButton newBtn { "New" }, dupBtn { "Duplicate" }, delBtn { "Delete" },
                     renameBtn { "Rename" }, assignBtn { "Use on selected" },
                     closeBtn { "Close" };
    juce::TextEditor nameEd;
    juce::TextButton presetBtn[5];
    juce::ComboBox libraryBox;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AmpTableEditor)
};
