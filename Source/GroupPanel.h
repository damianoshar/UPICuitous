#pragma once
#include <JuceHeader.h>
#include "UpicModel.h"
#include "OverlayCard.h"
#include "CardTheme.h"
#include "ListTheme.h"
#include "ControlTheme.h"
#include "TextTheme.h"
#include "TypeTheme.h"   // R5.26: the app's typography, at an edge of its own

//==============================================================================
// WP3: the arc-group panel.
//
// A group is a named set of arcs with shared, non-destructive attributes:
// mute, solo, gain, transpose and timbre overrides (wave / envelope /
// amplitude table). The panel edits the GROUPS, never the arcs' own data:
// "Add selection" and "Remove selection" change membership, and deleting a
// group leaves every arc exactly as it was.
//
// It is an in-app overlay for the same reason the other editors are:
// Android has no closable dialog windows. Slider gestures are wrapped in one
// undo transaction each (onLevelsBegin / onLevelsEnd).
//==============================================================================
class GroupPanel : public juce::Component
{
public:
    struct BankItem { int id = -1; juce::String name; };

    std::function<void (int index)> onSelectIndex;
    std::function<void (int index, const juce::String& name)> onRename;
    std::function<void (int index, bool muted, bool solo)> onMuteSolo;
    std::function<void (int index)> onLevelsBegin;
    std::function<void (int index, float gain, double transpose)> onLevels;
    std::function<void (int index)> onLevelsEnd;
    // kind: 0 wave, 1 envelope, 2 amplitude table, 3 mixer channel
    std::function<void (int index, int kind, int id)> onOverride;
    std::function<void()> onNew, onDelete, onAddSelection, onRemoveSelection,
                          onSelectMembers, onClose;

    GroupPanel()
    {
        setName ("groupPanel");
        setWantsKeyboardFocus (true);

        for (auto* b : { &newBtn, &delBtn, &addBtn, &removeBtn, &selectBtn,
                         &renameBtn, &closeBtn })
        {
            b->setColour (juce::TextButton::buttonColourId,
                          juce::Colour (upic::control_theme::look().buttonFace));
            addAndMakeVisible (b);
        }
        newBtn.setName ("grpNewBtn");       delBtn.setName ("grpDelBtn");
        addBtn.setName ("grpAddBtn");       removeBtn.setName ("grpRemoveBtn");
        selectBtn.setName ("grpSelectBtn"); renameBtn.setName ("grpRenameBtn");
        closeBtn.setName ("grpCloseBtn");

        newBtn.setTooltip ("Add a group to the page");
        delBtn.setTooltip ("Delete the selected group (its arcs keep their own data)");
        addBtn.setTooltip ("Put the selected arcs in the selected group");
        removeBtn.setTooltip ("Take the selected arcs out of the selected group");
        selectBtn.setTooltip ("Select the arcs that belong to the selected group");
        renameBtn.setTooltip ("Rename the selected group");
        closeBtn.setTooltip ("Close the group panel");

        newBtn.onClick = [this] { if (onNew) onNew(); };
        delBtn.onClick = [this] { if (onDelete) onDelete(); };
        addBtn.onClick = [this] { if (onAddSelection) onAddSelection(); };
        removeBtn.onClick = [this] { if (onRemoveSelection) onRemoveSelection(); };
        selectBtn.onClick = [this] { if (onSelectMembers) onSelectMembers(); };
        renameBtn.onClick = [this] { commitRename(); };
        closeBtn.onClick = [this] { close(); };

        nameEd.setName ("grpNameEd");
        nameEd.onReturnKey = [this] { commitRename(); };
        addAndMakeVisible (nameEd);

        muteBtn.setName ("grpMuteBtn"); soloBtn.setName ("grpSoloBtn");
        muteBtn.setClickingTogglesState (true);
        soloBtn.setClickingTogglesState (true);
        muteBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xffa04a4a));
        soloBtn.setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4a8a4a));
        muteBtn.setTooltip ("Silence every arc in the group");
        soloBtn.setTooltip ("Play only the soloed group(s)");
        muteBtn.onClick = [this] { commitMuteSolo(); };
        soloBtn.onClick = [this] { commitMuteSolo(); };
        addAndMakeVisible (muteBtn);
        addAndMakeVisible (soloBtn);

        setupSlider (gainSl, "grpGainSl", "The group's level (0..2)");
        setupSlider (transposeSl, "grpTransposeSl",
                     "The group's transpose in semitones, applied after the space map");
        gainSl.setRange (0.0, 2.0, 0.001);
        transposeSl.setRange (-48.0, 48.0, 0.1);
        gainSl.onValueChange = [this] { commitLevels(); };
        transposeSl.onValueChange = [this] { commitLevels(); };
        gainSl.onDragStart = [this] { if (onLevelsBegin) onLevelsBegin (sel); };
        transposeSl.onDragStart = [this] { if (onLevelsBegin) onLevelsBegin (sel); };
        gainSl.onDragEnd = [this] { if (onLevelsEnd) onLevelsEnd (sel); };
        transposeSl.onDragEnd = [this] { if (onLevelsEnd) onLevelsEnd (sel); };

        gainLab.setName ("grpGainLab");   transposeLab.setName ("grpTransposeLab");
        gainLab.setText ("Gain", juce::dontSendNotification);
        transposeLab.setText ("Transpose", juce::dontSendNotification);
        for (auto* l : { &gainLab, &transposeLab })
        {
            l->setFont (upic::type_theme::font (upic::type_theme::look().small));
            l->setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (l);
        }

        for (int k = 0; k < 4; ++k)
        {
            overrideBox[k].setName (overrideBoxName (k));
            overrideBox[k].setTooltip ("The group's override; 'As arc' keeps the arc's own");
            overrideBox[k].onChange = [this, k]
            {
                if (sel < 0 || sel >= (int) shownGroups.size()) return;
                const int id = overrideBox[k].getSelectedId() <= 1
                                   ? -1 : overrideBox[k].getSelectedId() - 2;
                if (onOverride) onOverride (sel, k, id);
            };
            addAndMakeVisible (overrideBox[k]);
        }
        for (auto* l : { &waveLab, &envLab, &ampLab, &chLab })
        {
            l->setFont (upic::type_theme::font (upic::type_theme::look().small));
            l->setJustificationType (juce::Justification::centredRight);
            addAndMakeVisible (l);
        }
        waveLab.setText ("Wave", juce::dontSendNotification);
        envLab.setText ("Env", juce::dontSendNotification);
        ampLab.setText ("Amp table", juce::dontSendNotification);
        chLab.setText ("Ch", juce::dontSendNotification);

        setVisible (false);
    }

    //--------------------------------------------------------------------------
    void open (const std::vector<upic::ArcGroup>& groups,
               const std::vector<int>& memberCounts,
               const std::vector<BankItem>& waves,
               const std::vector<BankItem>& envs,
               const std::vector<BankItem>& tables,
               const std::vector<BankItem>& chans,
               int index)
    {
        setBank (groups, memberCounts, waves, envs, tables, chans, index);
        setVisible (true);
        toFront (true);
        grabKeyboardFocus();
        repaint();
    }

    void setBank (const std::vector<upic::ArcGroup>& groups,
                  const std::vector<int>& memberCounts,
                  const std::vector<BankItem>& waves,
                  const std::vector<BankItem>& envs,
                  const std::vector<BankItem>& tables,
                  const std::vector<BankItem>& chans,
                  int index)
    {
        shownGroups = groups;
        counts = memberCounts;
        sel = shownGroups.empty() ? -1
                                  : juce::jlimit (0, (int) shownGroups.size() - 1, index);
        const bool on = sel >= 0;
        for (auto* b : { &delBtn, &renameBtn, &addBtn, &removeBtn, &selectBtn })
            b->setEnabled (on);
        nameEd.setEnabled (on);
        muteBtn.setEnabled (on);
        soloBtn.setEnabled (on);
        gainSl.setEnabled (on);
        transposeSl.setEnabled (on);
        for (auto& b : overrideBox) b.setEnabled (on);

        if (on)
        {
            const upic::ArcGroup& g = shownGroups[(size_t) sel];
            nameEd.setText (g.name, false);
            muteBtn.setToggleState (g.muted, juce::dontSendNotification);
            soloBtn.setToggleState (g.solo, juce::dontSendNotification);
            gainSl.setValue (g.gain, juce::dontSendNotification);
            transposeSl.setValue (g.transposeSemitones, juce::dontSendNotification);
            fillOverride (0, waves, g.waveformId);
            fillOverride (1, envs, g.envelopeId);
            fillOverride (2, tables, g.amplitudeTableId);
            fillOverride (3, chans, g.channelId);
        }
        repaint();
    }

    // The toolbar's slider theme (the panel's sliders are children of the
    // main component, so the interface checks count them too).
    void themeSliders()
    {
        const auto& look = upic::control_theme::look().slider;
        for (auto* s : { &gainSl, &transposeSl })
        {
            s->setColour (juce::Slider::backgroundColourId,     juce::Colour (look.background));
            s->setColour (juce::Slider::trackColourId,          juce::Colour (look.track));
            s->setColour (juce::Slider::thumbColourId,          juce::Colour (look.thumb));
            s->setColour (juce::Slider::textBoxTextColourId,    juce::Colour (look.text));
            s->setColour (juce::Slider::textBoxOutlineColourId, juce::Colour (look.outline));
        }
    }

    int selectedIndex() const { return sel; }
    bool isOpen() const { return isVisible(); }

    void close()
    {
        setVisible (false);
        if (onClose) onClose();
    }

    //--------------------------------------------------------------------------
    juce::Rectangle<int> cardRect() const
    {
        // R5.11: the card's rectangle is the overlay shell's rule.
        const auto r = upic::overlay_card::cardFor (upic::overlay_card::Shell::Group,
                                                    getWidth(), getHeight());
        return juce::Rectangle<int> (r.x, r.y, r.w, r.h);
    }

    // The group column: the list, then the New / Delete row under it.
    juce::Rectangle<int> listColumn() const
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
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

    void paint (juce::Graphics& g) override
    {
        // R5.12: the card's frame is the theme's frame.
        g.fillAll (juce::Colour (upic::card_theme::look().backdrop));
        auto card = cardRect();
        g.setColour (juce::Colour (upic::card_theme::look().fill));
        g.fillRoundedRectangle (card.toFloat(), upic::card_theme::look().radius);
        g.setColour (juce::Colour (upic::card_theme::look().border));
        g.drawRoundedRectangle (card.toFloat().reduced (upic::card_theme::look().borderInset),
                                upic::card_theme::look().radius, upic::card_theme::look().borderWidth);

        g.setFont (upic::type_theme::font (upic::type_theme::look().title));
        g.setColour (juce::Colour (0xffc8c8d0));
        g.drawText ("Arc groups", card.reduced (18, 0).removeFromTop (titleH),
                    juce::Justification::centredLeft);

        auto list = listRect();
        g.setColour (juce::Colour (upic::list_theme::look().fill));
        g.fillRect (list);
        g.setColour (juce::Colour (upic::list_theme::look().border));
        g.drawRect (list, upic::list_theme::look().borderWidth);
        for (int i = 0; i < (int) shownGroups.size(); ++i)
        {
            auto row = juce::Rectangle<int> (list.getX() + 2, list.getY() + 2 + i * rowH,
                                             list.getWidth() - 4, rowH);
            if (! list.contains (row)) break;
            const auto& grp = shownGroups[(size_t) i];
            if (i == sel)
            {
                g.setColour (juce::Colour (upic::list_theme::look().selectedRow));
                g.fillRect (row);
            }
            g.setColour (grp.colour);
            g.fillRect (row.removeFromLeft (10).reduced (2, 5));
            g.setColour (juce::Colour (upic::text_theme::look().row));
            g.setFont (upic::type_theme::font (upic::type_theme::look().body));
            juce::String t = grp.name;
            const int n = (i < (int) counts.size()) ? counts[(size_t) i] : 0;
            t += "  (" + juce::String (n) + ")";
            if (grp.muted) t += " M";
            if (grp.solo) t += " S";
            g.drawText (t, row.reduced (6, 0), juce::Justification::centredLeft, true);
        }

        if (shownGroups.empty())
        {
            g.setColour (juce::Colour (0xff7a7a88));
            g.setFont (upic::type_theme::font (upic::type_theme::look().small));
            g.drawFittedText ("No groups yet. Select arcs and press New,\n"
                              "then Add sel.",
                              list.reduced (10), juce::Justification::centred, 3);
        }
        g.setColour (juce::Colour (0xff7a7a88));
        g.setFont (upic::type_theme::font (upic::type_theme::look().caption));
        g.drawText ("groups never change the arcs' own data",
                    card.reduced (18, 0).removeFromBottom (16),
                    juce::Justification::centredLeft);
    }

    void resized() override
    {
        auto inner = cardRect().reduced (upic::overlay_card::kPaddingX, upic::overlay_card::kPaddingY);
        inner.removeFromTop (titleH);
        auto bottom = inner.removeFromBottom (bottomH).reduced (0, 4);
        inner.removeFromLeft (listW + 16);

        closeBtn.setBounds (bottom.removeFromRight (64));
        bottom.removeFromRight (8);
        selectBtn.setBounds (bottom.removeFromRight (74));
        bottom.removeFromRight (4);
        removeBtn.setBounds (bottom.removeFromRight (70));
        bottom.removeFromRight (4);
        addBtn.setBounds (bottom.removeFromRight (70));

        auto lrow = listColumn().removeFromBottom (listButtonH);
        newBtn.setBounds (lrow.removeFromLeft (58));
        lrow.removeFromLeft (4);
        delBtn.setBounds (lrow.removeFromLeft (54));

        auto renameRow = inner.removeFromTop (26);
        renameBtn.setBounds (renameRow.removeFromRight (66));
        renameRow.removeFromRight (6);
        nameEd.setBounds (renameRow);

        auto ms = inner.removeFromTop (28);
        muteBtn.setBounds (ms.removeFromLeft (60));
        ms.removeFromLeft (6);
        soloBtn.setBounds (ms.removeFromLeft (60));

        auto gr = inner.removeFromTop (30);
        gainLab.setBounds (gr.removeFromLeft (70));
        gainSl.setBounds (gr.removeFromLeft (juce::jmin (300, gr.getWidth())));

        auto tr = inner.removeFromTop (30);
        transposeLab.setBounds (tr.removeFromLeft (70));
        transposeSl.setBounds (tr.removeFromLeft (juce::jmin (300, tr.getWidth())));

        // the four overrides: the wave, the envelope, the amplitude table
        // and the mixer channel the group's arcs are routed to
        auto ovr = inner.removeFromTop (140).reduced (0, 4);
        const int h = ovr.getHeight() / 4;
        for (int k = 0; k < 4; ++k)
        {
            auto row = ovr.removeFromTop (h);
            auto* lab = (k == 0 ? &waveLab : (k == 1 ? &envLab
                                  : (k == 2 ? &ampLab : &chLab)));
            lab->setBounds (row.removeFromLeft (70));
            overrideBox[k].setBounds (row.removeFromLeft (juce::jmin (260, row.getWidth())));
        }
    }

    void mouseDown (const juce::MouseEvent& e) override
    {
        if (! cardRect().contains (e.getPosition()))
        {
            close();
            return;
        }
        auto list = listRect();
        if (! list.contains (e.getPosition())) return;
        const int i = (e.getPosition().y - list.getY() - 2) / rowH;
        if (i >= 0 && i < (int) shownGroups.size())
        {
            sel = i;
            if (onSelectIndex) onSelectIndex (sel);
            setBank (shownGroups, counts, bankWaves, bankEnvs, bankTables, bankChannels, sel);
        }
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

    //--------------------------------------------------------------------------
    // The selftest drives the commands without pixels.
    void selectRowForTest (int i)
    {
        if (i < 0 || i >= (int) shownGroups.size()) return;
        sel = i;
        if (onSelectIndex) onSelectIndex (sel);
        repaint();
    }
    void newForTest() { if (onNew) onNew(); }
    void deleteForTest() { if (onDelete) onDelete(); }
    void addSelForTest() { if (onAddSelection) onAddSelection(); }
    void removeSelForTest() { if (onRemoveSelection) onRemoveSelection(); }
    void selectMembersForTest() { if (onSelectMembers) onSelectMembers(); }
    void renameForTest (const juce::String& n)
    {
        nameEd.setText (n, false);
        commitRename();
    }
    void setMuteForTest (bool on)
    {
        muteBtn.setToggleState (on, juce::sendNotificationSync);
    }
    void setSoloForTest (bool on)
    {
        soloBtn.setToggleState (on, juce::sendNotificationSync);
    }
    void setGainForTest (float v)
    {
        gainSl.setValue (v, juce::sendNotificationSync);
    }
    void setTransposeForTest (double v)
    {
        transposeSl.setValue (v, juce::sendNotificationSync);
    }
    void setOverrideForTest (int kind, int id)
    {
        if (kind < 0 || kind > 3) return;
        overrideBox[kind].setSelectedId (id < 0 ? 1 : id + 2, juce::sendNotificationSync);
    }

private:
    static constexpr int titleH = 26;
    static constexpr int bottomH = 34;
    static constexpr int listW = 230;
    static constexpr int rowH = 22;
    static constexpr int listButtonH = 28;

    void setupSlider (juce::Slider& s, const juce::String& name, const juce::String& tip)
    {
        s.setName (name);
        s.setSliderStyle (juce::Slider::LinearHorizontal);
        s.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 20);
        s.setTooltip (tip);
        addAndMakeVisible (s);
    }

    // The combo's item id is the bank's own id plus two (one is "As arc"),
    // so the picked id is the item's REAL id - not its place in the list.
    // The banks do not have to be numbered without holes: a bank whose ids
    // are 0, 2, 5 (a deleted item leaves a hole) used to hand the app the
    // list's index, and the app - which checks the id against the bank -
    // refused the override.
    void fillOverride (int kind, const std::vector<BankItem>& items, int id)
    {
        auto& box = overrideBox[kind];
        box.clear (juce::dontSendNotification);
        box.addItem ("As arc", 1);
        for (int i = 0; i < (int) items.size(); ++i)
        {
            const int itemId = items[(size_t) i].id;
            if (itemId < 0) continue;   // an entry without an id cannot be picked
            box.addItem (items[(size_t) i].name, itemId + 2);
        }
        bankOf (kind) = items;
        const int wanted = id < 0 ? 1 : id + 2;
        box.setSelectedId (wanted, juce::dontSendNotification);
        // an id that is not in the bank (a dangling reference) falls back to
        // "As arc" instead of leaving the combo empty
        if (box.getSelectedId() != wanted)
            box.setSelectedId (1, juce::dontSendNotification);
    }

    std::vector<BankItem>& bankOf (int kind)
    {
        return kind == 0 ? bankWaves : (kind == 1 ? bankEnvs
                                  : (kind == 2 ? bankTables : bankChannels));
    }

    static const char* overrideBoxName (int kind)
    {
        return kind == 0 ? "grpWaveBox" : (kind == 1 ? "grpEnvBox"
                                  : (kind == 2 ? "grpAmpBox" : "grpChBox"));
    }

    void commitRename()
    {
        if (sel < 0 || sel >= (int) shownGroups.size()) return;
        const auto n = nameEd.getText().trim();
        if (n.isEmpty()) return;
        if (onRename) onRename (sel, n);
    }

    void commitMuteSolo()
    {
        if (sel < 0 || sel >= (int) shownGroups.size()) return;
        if (onMuteSolo) onMuteSolo (sel, muteBtn.getToggleState(), soloBtn.getToggleState());
    }

    void commitLevels()
    {
        if (sel < 0 || sel >= (int) shownGroups.size()) return;
        if (onLevels) onLevels (sel, (float) gainSl.getValue(), transposeSl.getValue());
    }

    std::vector<upic::ArcGroup> shownGroups;
    std::vector<int> counts;
    std::vector<BankItem> bankWaves, bankEnvs, bankTables, bankChannels;
    int sel = -1;

    juce::TextButton newBtn { "New" }, delBtn { "Del" }, addBtn { "Add sel." },
                     removeBtn { "Remove" }, selectBtn { "Select" },
                     renameBtn { "Rename" }, closeBtn { "Close" };
    juce::TextButton muteBtn { "Mute" }, soloBtn { "Solo" };
    juce::TextEditor nameEd;
    juce::Slider gainSl, transposeSl;
    juce::Label gainLab, transposeLab, waveLab, envLab, ampLab, chLab;
    juce::ComboBox overrideBox[4];

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (GroupPanel)
};
