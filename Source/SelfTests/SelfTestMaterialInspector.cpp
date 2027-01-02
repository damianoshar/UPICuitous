#include <JuceHeader.h>
#include "SelfTest.h"
#include "SelfTestAccess.h"
#include "../MainComponent.h"
#include "../Knob.h"
#include "../MaterialInspector.h"

#include <algorithm>
#include <map>
#include <vector>

//==============================================================================
// R5.6 (the review's R048, section 28): the material inspector - the contract.
//
// The material inspector is the tab strip above the canvas (Osc | Sample |
// Live | PM) and the material card under it: the current tab's own controls.
// The Bank (U9g) is the fifth material on the card and the canvas, and it has
// no tab button yet - that is U9h.
// The review asks for the inspector to be decomposed:
//
//   "| `buildMaterialControls()`                                | MaterialInspector          |"
//   "| `buildPmControls()`                                      | PhaseModulationPanel       |"
//   "| `buildSampleControls()`                                  | SampleMaterialPanel        |"
//   "| `buildLiveInputControls()`                               | LiveInputPanel             |"
//   (section 28)
//
// This suite is the inspector's contract, and it comes before the move, as
// every phase in this wave does. It pins what the inspector does today:
//
// - the tabs: exactly one is on, and the tab follows the material;
// - the hint: each material explains itself in the sidebar;
// - the canvas: the material is the canvas's layer;
// - the material card: each material's own controls, in the card's order;
// - the shared controls: the Ref belongs to the Sample and the Live tab, the
//   carrier wave to the Osc and the PM tab.
//
// The suite drives the real component: it clicks the tab buttons and reads
// the card the layout built.

namespace
{
    // --- the component's children --------------------------------------------

    juce::Component* findByName (juce::Component& c, const juce::String& name)
    {
        if (c.getName() == name) return &c;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findByName (*c.getChildComponent (i), name)) return r;
        return nullptr;
    }

    juce::TextButton* findButton (juce::Component& c, const juce::String& text)
    {
        for (int i = 0; i < c.getNumChildComponents(); ++i)
        {
            auto* child = c.getChildComponent (i);
            if (auto* b = dynamic_cast<juce::TextButton*> (child))
                if (b->getButtonText() == text) return b;
        }
        return nullptr;
    }

    // --- the material card ---------------------------------------------------

    // One cell of the material card: the caption above the control and the
    // control's kind.
    struct Cell
    {
        juce::String text;
        int bottom = 0;   // the row's bottom - the reading order
        int x = 0;
        int top = 0;      // the cell's own top
        int right = 0;    // the cell's own right edge
    };

    const char* kindOf (juce::Component* c)
    {
        if (dynamic_cast<upic::Knob*> (c) != nullptr) return "Knob";
        if (dynamic_cast<juce::ToggleButton*> (c) != nullptr) return "Toggle";
        if (dynamic_cast<juce::TextButton*> (c) != nullptr) return "Button";
        if (dynamic_cast<juce::ComboBox*> (c) != nullptr) return "Combo";
        if (dynamic_cast<juce::Label*> (c) != nullptr) return "Label";
        return "Control";
    }

    // The fingerprint of a control in the material card: the caption above it
    // (or the caption it draws itself) and its kind.
    juce::String fingerprintOf (juce::Component* widget, juce::Component* label)
    {
        if (widget == nullptr) return "?";

        juce::String caption;
        if (auto* lab = dynamic_cast<juce::Label*> (label))
            caption = lab->getText();
        if (caption.isEmpty())
        {
            if (auto* k = dynamic_cast<upic::Knob*> (widget)) caption = k->getCellCaption();
            else if (auto* b = dynamic_cast<juce::Button*> (widget)) caption = b->getButtonText();
        }
        return caption + "|" + kindOf (widget);
    }
    // The material card's cells, in the card's reading order (the row's
    // bottom, then the column).
    std::vector<Cell> materialCard (MainComponent& mc)
    {
        const auto card = SelfTestAccess::toolbarCardBoundsForGroup (mc, "material");

        std::vector<juce::Component*> inCard;
        for (int i = 0; i < mc.getNumChildComponents(); ++i)
        {
            auto* c = mc.getChildComponent (i);
            if (c == nullptr || ! c->isVisible()) continue;
            // the card's disclosure toggle is the card's header, not a cell
            if (c->getName() == "materialFoldBtn") continue;
            const auto b = c->getBounds();
            if (b.isEmpty()) continue;
            if (! card.contains (b.getCentre())) continue;
            inCard.push_back (c);
        }

        // a cell's caption sits directly above its control
        std::map<juce::Component*, juce::Component*> captions;
        for (auto* c : inCard)
        {
            auto* lab = dynamic_cast<juce::Label*> (c);
            if (lab == nullptr) continue;
            for (auto* other : inCard)
            {
                if (other == c) continue;
                const auto ob = other->getBounds();
                if (ob.getX() != c->getBounds().getX()) continue;
                if (ob.getY() != c->getBounds().getBottom()) continue;
                captions[other] = lab;
                break;
            }
        }

        std::vector<Cell> cells;
        for (auto* c : inCard)
        {
            if (dynamic_cast<juce::Label*> (c) != nullptr) continue;   // a caption
            Cell cell;
            auto it = captions.find (c);
            juce::Component* label = (it != captions.end()) ? it->second : nullptr;
            cell.text = fingerprintOf (c, label);
            cell.bottom = c->getBounds().getBottom();
            cell.x = c->getBounds().getX();
            cell.top = c->getBounds().getY();
            cell.right = c->getBounds().getRight();
            cells.push_back (cell);
        }

        std::sort (cells.begin(), cells.end(), [] (const Cell& a, const Cell& b)
        {
            if (a.bottom != b.bottom) return a.bottom < b.bottom;
            return a.x < b.x;
        });
        return cells;
    }

    juce::String cardText (const std::vector<Cell>& cells)
    {
        juce::String out;
        for (auto& c : cells)
        {
            if (out.isNotEmpty()) out += ", ";
            out += c.text;
        }
        return out;
    }

    // The card's cells, grouped into the rows that share a bottom: a row of
    // the card is a row of cells.
    std::vector<std::vector<Cell>> cardRows (const std::vector<Cell>& cells)
    {
        std::vector<std::vector<Cell>> rows;
        int lastBottom = -1;
        for (const auto& c : cells)
        {
            if (c.bottom != lastBottom)
            {
                rows.push_back ({});
                lastBottom = c.bottom;
            }
            rows.back().push_back (c);
        }
        return rows;
    }

    // The row that holds the cell with this fingerprint (an empty row if
    // the card does not hold it).
    const std::vector<Cell>& rowWith (const std::vector<std::vector<Cell>>& rows,
                                      const juce::String& fingerprint)
    {
        static const std::vector<Cell> empty;
        for (const auto& row : rows)
            for (const auto& c : row)
                if (c.text == fingerprint) return row;
        return empty;
    }

    // The edge's card, seen through the app's binding: the same cells, in the
    // card engine's reading order (the plain controls first, then the knobs).
    juce::String edgeCardText (MainComponent& mc,
                               const upic::material_inspector::Description& material)
    {
        std::vector<const upic::material_inspector::Cell*> ordered;
        for (auto& cell : material.card)
            if (cell.kind != upic::material_inspector::Kind::Knob) ordered.push_back (&cell);
        for (auto& cell : material.card)
            if (cell.kind == upic::material_inspector::Kind::Knob) ordered.push_back (&cell);

        juce::String out;
        for (auto* cell : ordered)
        {
            if (out.isNotEmpty()) out += ", ";
            out += fingerprintOf (SelfTestAccess::materialControl (mc, (int) cell->control),
                                  SelfTestAccess::materialControlLabel (mc, (int) cell->control));
        }
        return out;
    }
}

void upic::runMaterialInspectorChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // The materials, their tabs, their hints and their cards.
    //
    // The card's cells are in the card's reading order, and the layout puts
    // the plain controls first and the knobs after them (the card engine
    // keeps the rows even that way).
    //
    // The table is keyed by the mode, not by its position: the modes run
    // 0,1,2,3,5, and the gap at 4 is GENDYN on the host material, never a
    // canvas mode - so no material here has a tab-less entry.
    struct Material
    {
        int mode;
        const char* tab;   // the button's caption, which is the edge's name
        const char* hint;
        const char* card;
    };

    const Material materials[] =
    {
        { 0, "Osc", "Osc: draw arcs on the wavetable\nWave = carrier, Env = amplitude",
          "Wave as|Combo, Rate|Knob, Depth|Knob" },
        { 1, "Sample", "Sample: Pitch sets how arcs transpose the slot\nReference = unison",
          "Slot|Combo, Load sample|Button, Reverse|Button, Pitch|Combo, Normalise|Button, "
          "Fade|Button, Reset|Button, Monitor|Toggle, Capture|Button, Slot -> Wave|Button, "
          "Extract|Button, Reference|Knob, Level|Knob, Grain|Knob, Input|Knob" },
        { 2, "Live", "Live: arcs multiply the input pitch\n1x = input, 2x = octave up",
          "Pitch|Combo, Reverse length|Combo, Reverse|Button, Reference|Knob, Grain|Knob" },
        { 3, "PM", "PM: Ratio x Index into the carrier phase\nIndex env shapes the modulation index",
          "Operators|Combo, Preset|Combo, Index env|Combo, Import|Button, Export|Button, "
          "Ratio|Knob, Index|Knob, Feedback|Knob" },
        { 5, "Bank", "Bank: every partial rides the arc's pitch\nCount = voices, Rolloff tilts them down",
          "Odd only|Button, Normalise|Button, Partials|Knob, Base|Knob, Rolloff|Knob" }
    };

    auto mcHolder = std::make_unique<MainComponent>();
    auto& mc = *mcHolder;
    mc.setSize (1280, 800);

    // The hint label and the carrier wave are named; the tabs are found by
    // their text.
    auto* hintLab = dynamic_cast<juce::Label*> (findByName (mc, "matHintLab"));
    auto* waveBox = dynamic_cast<juce::ComboBox*> (findByName (mc, "waveBox"));
    check (hintLab != nullptr, "R5.6 the material's hint is there");
    check (waveBox != nullptr, "R5.6 the carrier wave is there");

    // The table finds the buttons by their captions, so a caption the app
    // renames without the edge renaming would read as "the tab is there"
    // failing for a material that has one. This row says which of the two
    // names disagree.
    {
        juce::String disagree;
        for (const auto& material : materials)
        {
            const auto& edge = upic::material_inspector::describe (material.mode);
            if (juce::String (edge.name) != material.tab)
                disagree << " " << material.mode << ":" << edge.name << "/" << material.tab;
        }
        check (disagree.isEmpty(), "U9h a tab's caption is the edge's name", disagree.trimStart());
    }

    for (const auto& material : materials)
    {
        // --- the tab ---------------------------------------------------------
        //
        // Every material is entered by the click a user makes: the tab is the
        // door, and the door is the button below it.
        auto* tab = findButton (mc, material.tab);
        check (tab != nullptr, "R5.6 the material's tab is there", material.tab);
        if (tab == nullptr)
            continue;
        tab->onClick();   // the tab asks the app for the material

        // exactly one tab is on, and it is this one. The row is written from
        // the table, so a fifth material adds an instance instead of renaming
        // the row.
        {
            juce::String on;
            int count = 0;
            for (const auto& other : materials)
            {
                auto* otherTab = findButton (mc, other.tab);
                if (otherTab == nullptr) continue;
                if (otherTab->getToggleState())
                {
                    ++count;
                    on = other.tab;
                }
            }
            check (count == 1 && on == material.tab,
                   "R5.6 the material's tab is the one that is on",
                   on + " (" + juce::String (count) + ")");
        }

        // --- the hint --------------------------------------------------------
        check (hintLab != nullptr && hintLab->getText() == material.hint,
               "R5.6 the material says what it is",
               hintLab != nullptr ? hintLab->getText() : juce::String ("no label"));

        // --- the canvas ------------------------------------------------------
        check (SelfTestAccess::scoreEditor (mc).getLayer() == material.mode,
               "R5.6 the material is the canvas's layer",
               juce::String (SelfTestAccess::scoreEditor (mc).getLayer()));

        // --- the card --------------------------------------------------------
        {
            const auto cells = materialCard (mc);
            check (cardText (cells) == material.card,
                   "R5.6 the material's card holds its own controls",
                   cardText (cells));
        }

        // --- the shared controls ---------------------------------------------
        // The Ref belongs to the Sample and the Live tab, the carrier wave to the
        // Osc and the PM tab.
        {
            const bool wantsWave = (material.mode == 0 || material.mode == 3);
            check (waveBox != nullptr && waveBox->isVisible() == wantsWave,
                   "R5.6 the carrier wave belongs to the Osc and the PM tab",
                   waveBox != nullptr ? (waveBox->isVisible() ? "shown" : "hidden")
                                      : juce::String ("no box"));
        }

        // --- the edge and the app (R5.6) --------------------------------------
        //
        // The edge says what the material shows; the app binds the roles to
        // its widgets; the layout asks the edge what to draw. These three
        // checks pin the three against each other.
        {
            const auto& edge = upic::material_inspector::describe (material.mode);

            // the app shows exactly what the edge says
            int wrong = 0;
            for (auto role : upic::material_inspector::allControls())
            {
                auto* widget = SelfTestAccess::materialControl (mc, (int) role);
                if (widget == nullptr) continue;
                if (widget->isVisible() != edge.shows (role)) ++wrong;
            }
            check (wrong == 0, "R5.6 the visibility follows the edge",
                   juce::String (wrong));

            // the card the layout built is the edge's card
            check (edgeCardText (mc, edge) == material.card,
                   "R5.6 the material's card is the edge's card",
                   edgeCardText (mc, edge));

            // the tab and the hint are the edge's words
            //
            // The button's own caption and tooltip are compared with the edge's,
            // not with the table - the table is what finds the button, so a
            // literal that drifted from the edge is caught by the row above.
            check (tab->getButtonText() == edge.name
                   && tab->getTooltip() == edge.tooltip,
                   "R5.6 the material's tab is the edge's tab",
                   tab->getButtonText());
            check (hintLab != nullptr && hintLab->getText() == edge.hint,
                   "R5.6 the material's hint is the edge's hint",
                   hintLab != nullptr ? hintLab->getText() : juce::String ("no label"));
        }
    }

    // --- v1.35: the Sample card is two rows --------------------------------
    //
    // The user asked for the Sample card to follow the Pitch card's layout:
    // the slot row (Slot, Load sample, Reverse, Pitch) and the edits row
    // (Normalise, Fade, Reset, Monitor, Capture, Slot -> Wave, Extract). The
    // card's rows are read from the layout itself: the cells that share a row
    // share its bottom.
    //
    // v1.36: the card's four knobs are the right column and span both rows
    // (the Pitch card's layout), so the two rows are neighbours instead of
    // being separated by the knobs' height.
    {
        auto* tab = findButton (mc, "Sample");
        if (tab != nullptr) tab->onClick();

        const auto cells = materialCard (mc);
        const auto rows = cardRows (cells);

        const char* const firstRow[] = { "Slot|Combo", "Load sample|Button",
                                         "Reverse|Button", "Pitch|Combo" };
        const char* const secondRow[] = { "Normalise|Button", "Fade|Button",
                                          "Reset|Button", "Monitor|Toggle",
                                          "Capture|Button", "Slot -> Wave|Button",
                                          "Extract|Button" };
        const char* const knobColumn[] = { "Reference|Knob", "Level|Knob",
                                           "Grain|Knob", "Input|Knob" };

        const auto rowText = [] (const std::vector<Cell>& row) -> juce::String
        {
            juce::String out;
            for (const auto& c : row)
            {
                if (out.isNotEmpty()) out += ", ";
                out += c.text;
            }
            return out;
        };

        bool ok = rows.size() == 3
                  && rows[0].size() == (size_t) juce::numElementsInArray (firstRow)
                  && rows[1].size() == (size_t) juce::numElementsInArray (secondRow)
                  && rows[2].size() == (size_t) juce::numElementsInArray (knobColumn);
        juce::String detail;
        if (ok)
        {
            for (int i = 0; i < (int) juce::numElementsInArray (firstRow); ++i)
                if (rows[0][(size_t) i].text != firstRow[i])
                {
                    ok = false;
                    detail << "row 1: " << rows[0][(size_t) i].text << "  ";
                }
            for (int i = 0; i < (int) juce::numElementsInArray (secondRow); ++i)
                if (rows[1][(size_t) i].text != secondRow[i])
                {
                    ok = false;
                    detail << "row 2: " << rows[1][(size_t) i].text << "  ";
                }
            for (int i = 0; i < (int) juce::numElementsInArray (knobColumn); ++i)
                if (rows[2][(size_t) i].text != knobColumn[i])
                {
                    ok = false;
                    detail << "knobs: " << rows[2][(size_t) i].text << "  ";
                }
        }
        else
        {
            detail << (int) rows.size() << " row(s): ";
            for (const auto& row : rows)
                detail << "[" << rowText (row) << "]  ";
        }
        check (ok, "v1.35 the Sample card is the slot row and the edits row",
               detail.trim());
    }

    // --- v1.36: the Sample card's knobs are a column that spans the rows ---
    //
    // The four knobs stand in the card's right column, each one as tall as
    // the column, and the two rows of buttons sit next to them. The knob
    // column must not leave an empty band between the rows.
    {
        auto* tab = findButton (mc, "Sample");
        if (tab != nullptr) tab->onClick();

        const auto cells = materialCard (mc);
        const auto rows = cardRows (cells);
        const auto& slotRow   = rowWith (rows, "Slot|Combo");
        const auto& editsRow  = rowWith (rows, "Normalise|Button");
        const auto& knobCells = rowWith (rows, "Reference|Knob");

        bool ok = slotRow.size() == 4 && editsRow.size() == 7 && knobCells.size() == 4;
        juce::String detail;
        if (ok)
        {
            // the knobs are one column: the same top, the same bottom, side
            // by side
            const int top = knobCells[0].top;
            const int bottom = knobCells[0].bottom;
            int previousRight = -1;
            for (const auto& k : knobCells)
            {
                if (k.top != top || k.bottom != bottom)
                {
                    ok = false;
                    detail << "the knobs do not share a column: " << k.text
                           << " " << k.top << ".." << k.bottom << "  ";
                }
                if (k.x <= previousRight)
                {
                    ok = false;
                    detail << k.text << " overlaps the knob before it  ";
                }
                previousRight = k.right;
            }

            // the column spans both rows: it starts at or above the slot row
            // and ends at or below the edits row
            int slotTop = slotRow[0].top;
            int editsBottom = editsRow[0].bottom;
            for (const auto& c : slotRow)  slotTop    = juce::jmin (slotTop, c.top);
            for (const auto& c : editsRow) editsBottom = juce::jmax (editsBottom, c.bottom);
            if (top > slotTop)
            {
                ok = false;
                detail << "the knob column starts below the slot row  ";
            }
            if (bottom < editsBottom)
            {
                ok = false;
                detail << "the knob column ends above the edits row  ";
            }

            // and the two rows are neighbours: the gap between them is
            // smaller than a button
            const int gap = editsRow[0].top - slotRow[0].bottom;
            const int buttonH = editsRow[0].bottom - editsRow[0].top;
            if (gap >= buttonH)
            {
                ok = false;
                detail << "the rows are " << gap << " px apart (a button is "
                       << buttonH << " px)  ";
            }
        }
        else
        {
            detail << (int) slotRow.size() << " slot cell(s), "
                   << (int) editsRow.size() << " edit cell(s), "
                   << (int) knobCells.size() << " knob(s)  ";
        }
        check (ok, "v1.36 the Sample card's knobs are a column that spans the rows",
               detail.trim());
    }

    // --- the tab strip ------------------------------------------------------
    // The tabs are radio buttons: one is on at a time. The walk ends on the Bank
    // material, which lights none of them, so the strip is stood on a material
    // that has a button before it is counted.
    {
        if (auto* firstTab = findButton (mc, materials[0].tab)) firstTab->onClick();

        int on = 0;
        for (const auto& material : materials)
        {
            if (material.tab == nullptr) continue;
            auto* tab = findButton (mc, material.tab);
            if (tab != nullptr && tab->getToggleState()) ++on;
        }
        check (on == 1, "R5.6 the material's tabs are one at a time", juce::String (on));
    }

    // --- the edge's own contract --------------------------------------------
    //
    // The edge is data, and the data is checked here: it needs no window.
    {
        namespace mi = upic::material_inspector;

        // every role is bound to a widget of the app
        int unbound = 0;
        for (auto role : mi::allControls())
            if (SelfTestAccess::materialControl (mc, (int) role) == nullptr) ++unbound;
        check (unbound == 0, "R5.6 every material control is bound",
               juce::String (unbound));

        // The modes the edge describes, in order - read from the edge itself rather
        // than restated here, so this block asks the same question a caller does.
        // 4 is not one of them: GENDYN is mode 4 on the host material and never on an
        // arc, so the set skips the gap and describe() routes it onto the material
        // beside it.
        const auto& modes = mi::canvasModes();

        // the five materials are named, and each of them says something
        {
            const char* const names[] = { "Osc", "Sample", "Live", "PM", "Bank" };
            bool ok = true;
            juce::String detail;
            for (int i = 0; i < (int) modes.size(); ++i)
            {
                // The list below is what this row expects the edge to say, so a
                // material the edge has and the expectation does not is a disagreement,
                // not a shorter loop.
                if (i >= (int) juce::numElementsInArray (names))
                { ok = false; detail = "the edge carries a material this row does not name"; break; }
                const auto& d = mi::describe (modes[(size_t) i]);
                if (juce::String (d.name) != names[i]) { ok = false; detail = d.name; }
                if (d.material != (mi::Material) modes[(size_t) i])
                { ok = false; detail = "the description is not the mode it answers"; }
                if (d.hint == nullptr || *d.hint == '\0') { ok = false; detail = "no hint"; }
                if (d.tooltip == nullptr || *d.tooltip == '\0') { ok = false; detail = "no tooltip"; }
                if (d.card.empty()) { ok = false; detail = "an empty card"; }
            }
            check (ok, "R5.6 the edge names its five materials", detail);
        }

        // The set is a set. It ascends, so no mode appears twice; 4 is absent, because
        // GENDYN is a host material and never an arc; and every mode in it is its own
        // canvas mode, which is what makes this a claim about the edge rather than a
        // list of numbers checked against another list of numbers.
        {
            bool ascending = true, ownDoor = true;
            for (size_t i = 0; i < modes.size(); ++i)
            {
                const int m = modes[(size_t) i];
                if (mi::canvasModeFor (m) != m || mi::describe (m).material != (mi::Material) m)
                    ownDoor = false;
                if (i > 0 && m <= modes[i - 1]) ascending = false;
            }
            juce::String detail;
            for (const int m : modes) detail << m << " ";
            check (ascending && ownDoor && ! modes.empty()
                       && std::find (modes.begin(), modes.end(), 4) == modes.end(),
                   "R5.6 the canvas's material set ascends and every mode is its own",
                   detail.trim());
        }

        // the gap below the bank keeps the card it had before the bank existed
        check (&mi::describe (4) == &mi::describe (3)
               && mi::canvasModeFor (4) == 3,
               "R5.6 a caller holding the gap keeps the PM description");

        // the door every canvas goes through: the mode is clamped into the
        // materials that exist, and the gap closes onto the material beside it
        {
            const int given[]  = { -3, 0, 1, 2, 3, 4, 5, 6, 9 };
            const int wanted[] = {  0, 0, 1, 2, 3, 3, 5, 5, 5 };
            bool ok = true;
            juce::String detail;
            for (int i = 0; i < (int) juce::numElementsInArray (given); ++i)
            {
                const int got = mi::canvasModeFor (given[i]);
                if (got != wanted[i])
                {
                    ok = false;
                    detail << given[i] << " -> " << got << "  ";
                }
            }
            check (ok, "R5.6 every mode enters through one door", detail.trim());
        }

        // The host's material is a smaller domain than the canvas's, and the door
        // between them is here rather than at each caller: the piece format refuses a
        // stored voice material outside 0..3 outright - Source/PieceCodec.h:507 drops
        // the row instead of clamping it - so naming the bank to the host would lose
        // the material on the next load. The bank is mixed into the oscillator it
        // rides, which is what the host is told.
        {
            const int given[]  = { -3, 0, 1, 2, 3, 4, 5, 6, 9 };
            const int wanted[] = {  0, 0, 1, 2, 3, 3, 0, 0, 0 };
            bool ok = true;
            juce::String detail;
            for (int i = 0; i < (int) juce::numElementsInArray (given); ++i)
            {
                const int got = mi::hostMaterialModeFor (given[i]);
                if (got != wanted[i])
                {
                    ok = false;
                    detail << given[i] << " -> " << got << "  ";
                }
            }
            check (ok, "U9g the bank is named to the host as a material it can hold",
                   detail.trim());
        }

        // The invariant the codec needs, taken over every mode a caller can hold:
        // nothing the canvas can be on ever answers with a material the piece would
        // drop on read.
        {
            bool fits = true;
            juce::String detail;
            for (int mode = -4; mode <= 12; ++mode)
            {
                const int host = mi::hostMaterialModeFor (mode);
                if (host < 0 || host > 3)
                {
                    fits = false;
                    detail << mode << " -> " << host << "  ";
                }
            }
            check (fits, "U9g no canvas mode names the host a material the piece would lose",
                   detail.trim());
        }

        // the shared controls: the Ref belongs to the Sample and the Live
        // tab, the carrier wave to the Osc and the PM tab
        {
            int refShown = 0, waveShown = 0;
            for (int mode : modes)
            {
                const auto& d = mi::describe (mode);
                if (d.shows (mi::Control::Ref)) ++refShown;
                if (d.shows (mi::Control::Wave)) ++waveShown;
            }
            check (refShown == 2, "R5.6 the Ref belongs to two materials",
                   juce::String (refShown));
            check (waveShown == 2, "R5.6 the carrier wave belongs to two materials",
                   juce::String (waveShown));
        }

        // a card only holds controls the material shows
        {
            int wrong = 0;
            for (int mode : modes)
            {
                const auto& d = mi::describe (mode);
                for (auto& cell : d.card)
                    if (! d.shows (cell.control)) ++wrong;
            }
            check (wrong == 0, "R5.6 a card only holds controls the material shows",
                   juce::String (wrong));
        }

        // every control belongs to a material, and every material's control is
        // in its card or in a card of its own (the carrier wave lives in the
        // voice card)
        {
            int orphan = 0, uncarded = 0;
            for (auto role : mi::allControls())
            {
                bool shown = false, carded = false;
                for (int mode : modes)
                {
                    const auto& d = mi::describe (mode);
                    if (! d.shows (role)) continue;
                    shown = true;
                    for (auto& cell : d.card)
                        if (cell.control == role) carded = true;
                }
                if (! shown) ++orphan;
                if (shown && ! carded) ++uncarded;
            }
            check (orphan == 0, "R5.6 every material control belongs to a material",
                   juce::String (orphan));
            check (uncarded == 1, "R5.6 one control lives in another card",
                   juce::String (uncarded));
        }
    }
}
