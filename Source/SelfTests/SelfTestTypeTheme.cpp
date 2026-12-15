#include <JuceHeader.h>
#include "SelfTest.h"
#include "../MainComponent.h"
#include "../UpicLookAndFeel.h"
#include "../AmpTableEditor.h"
#include "../ArcListPanel.h"
#include "../ChannelPanel.h"
#include "../EnvelopeEditor.h"
#include "../FreqTableEditor.h"
#include "../GroupPanel.h"
#include "../Knob.h"
#include "../OverlayPanels.h"
#include "../PerformanceView.h"
#include "../SampleExtractPanel.h"
#include "../Sample.h"
#include "../ScoreViewBar.h"
#include "../SequencePanel.h"
#include "../TypeTheme.h"
#include "../Waveform.h"
#include "../WaveformEditor.h"

//==============================================================================
// R5.26 (the review's R055): the app's typography.
//
// The app writes its type down as literals, over and over: a size and a
// weight at every site that draws or sets a font. Sixteen type steps -
// eleven sizes and two weights - are spread over nineteen files.
//
// This suite is the typography's contract. It reads the app's type through
// the fonts themselves:
//
//   - the panels: the type each panel paints with, in order;
//   - the labels: the type each named label carries;
//   - the look and feel: the button's, the toggle's, the combo box's and the
//     label's font;
//   - the score view bar: the readout's and the fields' fonts;
//   - the score canvas: the grid's labels, the arcs' tags and the hints.
//
// The panels' type is read exactly, without measuring a pixel: JUCE's
// Graphics takes a graphics context, and the context's setFont is virtual,
// so a context that writes nothing and remembers the type it is given sees
// exactly what the panel drew with. Only a *change* is remembered - JUCE
// sets the font again for every text it draws, with the font that is
// already in force, and that is JUCE's doing, not the panel's.
//
// The move adds the checks that pin the edge against the app: the theme
// holds the type scale, and the app's type is the theme's.
//==============================================================================

namespace
{
    /** One type: a size and a weight. */
    struct Type
    {
        float height = 0.0f;
        bool bold = false;

        bool operator== (const Type& other) const
        { return height == other.height && bold == other.bold; }
    };

    /** The recorder: a graphics context that draws nothing and remembers the
        type it is given.

        JUCE's Graphics takes a graphics context (JUCE 8's
        LowLevelGraphicsContext), and the context's setFont is virtual - so
        this sees exactly the fonts a component sets while it paints, in the
        order it sets them. */
    struct FontRecorder : juce::LowLevelGraphicsContext
    {
        std::vector<Type> types;
        juce::Font current { juce::FontOptions{} };   // JUCE's own default

        void setFont (const juce::Font& f) override
        {
            const Type t { f.getHeight(), f.isBold() };
            if (types.empty() || ! (types.back() == t))
                types.push_back (t);
            current = f;
        }

        const juce::Font& getFont() override { return current; }

        bool isVectorDevice() const override { return false; }
        void setOrigin (juce::Point<int>) override {}
        void addTransform (const juce::AffineTransform&) override {}
        float getPhysicalPixelScaleFactor() const override { return 1.0f; }
        bool clipToRectangle (const juce::Rectangle<int>&) override { return true; }
        bool clipToRectangleList (const juce::RectangleList<int>&) override { return true; }
        void excludeClipRectangle (const juce::Rectangle<int>&) override {}
        void clipToPath (const juce::Path&, const juce::AffineTransform&) override {}
        void clipToImageAlpha (const juce::Image&, const juce::AffineTransform&) override {}
        bool clipRegionIntersects (const juce::Rectangle<int>&) override { return true; }
        juce::Rectangle<int> getClipBounds() const override { return { 0, 0, 10000, 10000 }; }
        bool isClipEmpty() const override { return false; }
        void saveState() override {}
        void restoreState() override {}
        void beginTransparencyLayer (float) override {}
        void endTransparencyLayer() override {}
        void setFill (const juce::FillType&) override {}
        void setOpacity (float) override {}
        void setInterpolationQuality (juce::Graphics::ResamplingQuality) override {}
        void fillRect (const juce::Rectangle<int>&, bool) override {}
        void fillRect (const juce::Rectangle<float>&) override {}
        void fillRectList (const juce::RectangleList<float>&) override {}
        void fillPath (const juce::Path&, const juce::AffineTransform&) override {}
        void drawImage (const juce::Image&, const juce::AffineTransform&) override {}
        void drawLine (const juce::Line<float>&) override {}
        void drawGlyphs (juce::Span<const uint16_t>, juce::Span<const juce::Point<float>>,
                         const juce::AffineTransform&) override {}
        std::unique_ptr<juce::ImageType> getPreferredImageTypeForTemporaryImages() const override
        { return std::make_unique<juce::SoftwareImageType>(); }
        uint64_t getFrameId() const override { return 1; }
    };

    /** The type a component paints with: the fonts it sets, in order. */
    std::vector<Type> typeOf (juce::Component& c)
    {
        FontRecorder rec;
        {
            juce::Graphics g (rec);
            c.paint (g);
        }
        return rec.types;
    }

    /** A type, written down: "14b". */
    juce::String describe (const Type& t)
    {
        return juce::String (t.height, 1) + (t.bold ? "b" : "p");
    }

    /** A run of type, written down: "14b 12p 10p". */
    juce::String describe (const std::vector<Type>& types)
    {
        juce::String out;
        for (const auto& t : types)
            out << describe (t) << " ";
        return out.trim();
    }

    juce::Component* findByName (juce::Component& c, const juce::String& n)
    {
        if (c.getName() == n)
            return &c;
        for (int i = 0; i < c.getNumChildComponents(); ++i)
            if (auto* r = findByName (*c.getChildComponent (i), n))
                return r;
        return nullptr;
    }

    /** The label that says that and has no name of its own. */
    juce::Label* findUnnamedLabel (juce::Component& c, const juce::String& text)
    {
        for (int i = 0; i < c.getNumChildComponents(); ++i)
        {
            auto* child = c.getChildComponent (i);
            if (auto* l = dynamic_cast<juce::Label*> (child))
                if (l->getName().isEmpty() && l->getText() == text)
                    return l;
            if (auto* l = findUnnamedLabel (*child, text))
                return l;
        }
        return nullptr;
    }

    /** The first text editor under a component. */
    juce::TextEditor* firstTextEditor (juce::Component& c)
    {
        for (int i = 0; i < c.getNumChildComponents(); ++i)
        {
            auto* child = c.getChildComponent (i);
            if (auto* e = dynamic_cast<juce::TextEditor*> (child))
                return e;
            if (auto* e = firstTextEditor (*child))
                return e;
        }
        return nullptr;
    }
}

void upic::runTypeThemeChecks (upic::SelfTest& t)
{
    auto check = [&t] (bool ok, const juce::String& name, const juce::String& detail = {})
    {
        t.check (ok, name, detail);
    };

    // --- the type the app writes down today ----------------------------------
    // The sixteen steps of the app's scale: eleven sizes, two weights.
    const Type arcTag       {  9.0f, true  };   // the score canvas' arc tags
    const Type columnHeader  {  9.5f, true  };   // the arc list's column header
    const Type caption       { 10.0f, false };   // the plots' captions
    const Type scoreLabel    { 10.0f, true  };   // the score canvas' labels
    const Type knobCaption   { 10.5f, true  };   // the knob's caption
    const Type small         { 11.0f, false };   // the small text
    const Type smallBold     { 11.0f, true  };   // the small labels
    const Type body          { 12.0f, false };   // the rows' text
    const Type section       { 12.0f, true  };   // the sections' labels
    const Type hint          { 12.5f, true  };   // the hints and the status line
    const Type warningCaption{ 13.0f, false };   // the warning's caption
    const Type heading       { 13.0f, true  };   // the MIDI and OSC headings
    const Type title         { 14.0f, true  };   // the panels' titles
    const Type interactive   { 15.0f, false };   // the interactive step: one per row
    const Type warningTitle  { 15.0f, true  };   // the warning's title
    const Type primary       { 16.0f, false };   // the primary action's row's step

    // The type a panel inherits when it sets none of its own: JUCE's default.
    const Type inherited { juce::Font().getHeight(), juce::Font().isBold() };

    // --- the panels' type -----------------------------------------------------
    // One check per panel: the type it paints with, in order.
    auto checkType = [&] (juce::Component& c, const std::vector<Type>& expected,
                          const juce::String& who)
    {
        const auto actual = typeOf (c);
        check (actual == expected,
               "R5.26 " + who + "'s type is the app's type",
               describe (actual) + (actual == expected ? juce::String()
                                                       : juce::String (" (expected ")
                                                     + describe (expected) + ")"));
    };

    {
        AmpTableEditor ed;
        std::vector<upic::Envelope> bank (1);
        bank[0].name = "R5.26";
        bank[0].points = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        ed.setBank (bank, std::vector<int> (1, 0), 0);
        ed.setBounds (0, 0, 1280, 800);
        checkType (ed, { title, body, caption }, "the amplitude table editor");
    }

    {
        ChannelPanel ch;
        std::vector<upic::Channel> bank (1);
        bank[0].name = "R5.26";
        bank[0].envelope = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
        ch.setChannels (bank, 0);
        ch.setBounds (0, 0, 1280, 800);
        checkType (ch, { title, body, caption }, "the mixer");
    }

    {
        FreqTableEditor fe;
        const double lo = 20.0, hi = 20000.0;
        upic::FreqSpaceDef def;
        def.editable = true;
        def.points = { { 0.0f, (float) std::log2 (lo) },
                       { 0.5f, (float) std::log2 (std::sqrt (lo * hi)) },
                       { 1.0f, (float) std::log2 (hi) } };
        fe.open (def, lo, hi, "R5.26");
        fe.setBounds (0, 0, 1280, 800);
        checkType (fe, { title, caption }, "the frequency table editor");
    }

    {
        GroupPanel gp;
        std::vector<upic::ArcGroup> groups (1);
        groups[0].name = "R5.26";
        groups[0].colour = juce::Colour (0xff5ac8fa);
        const std::vector<GroupPanel::BankItem> none;
        gp.setBank (groups, { 0, 0, 0 }, none, none, none, none, 0);
        gp.setBounds (0, 0, 1280, 800);
        checkType (gp, { title, body, caption }, "the group panel");
    }

    {
        PerformanceView pv;
        pv.setPages ({ "R5.26" }, { 2.0 }, 0);
        pv.addTrajectoryPoint (0, 0.5, 0.0);
        pv.setBounds (0, 0, 1280, 800);
        checkType (pv, { title, caption }, "the performance view");
    }

    {
        SequencePanel sp;
        upic::PerformanceSequence seq;
        seq.name = "R5.26";
        seq.points = { { 0.5, 0, 0.5 }, { 1.5, 0, 1.5 }, { 2.0, 0, 2.0 } };
        sp.setSequences ({ seq }, { 2.0 }, 0, false, false);
        sp.setBounds (0, 0, 1280, 800);
        checkType (sp, { title, caption }, "the sequence panel");
    }

    {
        // The sample panel's empty message is drawn with the type it
        // inherits - it sets none of its own. That is an outlier, and it
        // stays.
        SampleExtractPanel se;
        se.setBounds (0, 0, 1280, 800);
        checkType (se, { inherited }, "the sample panel");
    }

    {
        ClearOverlay co;
        co.setBounds (0, 0, 1280, 800);
        checkType (co, { warningTitle, warningCaption }, "the clear page warning");
    }

    {
        ArcListPanel panel;
        std::vector<ArcListPanel::Row> rows;
        ArcListPanel::Row head;
        head.kind = ArcListPanel::Row::group;
        head.title = "OSC  (1)";
        head.colour = juce::Colour (0xff64d2ff);
        rows.push_back (head);
        ArcListPanel::Row arc;
        arc.kind = ArcListPanel::Row::arc;
        arc.arcId = 1;
        arc.title = "#1";
        arc.hz = "220-440";
        arc.time = "1.0-2.0";
        arc.pageText = "p1";
        arc.spaceText = "S1";
        arc.showReverse = true;
        arc.showMode = true;
        arc.reversed = true;
        rows.push_back (arc);
        panel.setRows (rows);
        panel.setSelectedArcs (0, { 1 });
        panel.setBounds (0, 0, 600, 620);
        checkType (panel, { columnHeader, section, body, small, body }, "the arc list");
    }

    {
        // The two editors draw their captions with the size they set and the
        // weight they inherit.
        WaveformEditor we;
        std::vector<upic::Waveform> waves (1);
        waves[0].id = 1;
        waves[0].name = "R5.26";
        waves[0].makeSine();
        int selected = 0;
        we.bind (&waves, &selected);
        we.setBounds (0, 0, 1280, 800);
        checkType (we, { small, caption }, "the wave editor");

        // The same editor, showing a material rather than a wave.
        WaveformEditor material;
        std::vector<upic::SampleSlot> slots (1);
        slots[0].id = 1;
        slots[0].name = "R5.26";
        auto buffer = std::make_shared<juce::AudioBuffer<float>> (1, 256);
        buffer->clear();
        slots[0].data = buffer;
        material.setSampleView (&slots, 0);
        material.setBounds (0, 0, 1280, 800);
        checkType (material, { small, caption }, "the material editor");

        EnvelopeEditor ee;
        std::vector<upic::Envelope> envs (1);
        envs[0].id = 1;
        envs[0].name = "R5.26";
        int envSelected = 0;
        ee.bind (&envs, &envSelected);
        ee.setBounds (0, 0, 1280, 800);
        checkType (ee, { small, caption }, "the envelope editor");
    }

    // --- the labels' type -----------------------------------------------------
    // One check for a group of labels: the ones that are not there are
    // reported by name, the ones with the wrong type by their type.
    auto checkLabelsType = [&] (const juce::String& who,
                                 std::initializer_list<juce::Label*> labels,
                                 const Type& expected)
    {
        juce::String off;
        for (auto* l : labels)
        {
            if (l == nullptr)
            {
                off << " missing";
                continue;
            }
            const auto f = l->getFont();
            if (f.getHeight() != expected.height || f.isBold() != expected.bold)
                off << " " << (l->getName().isNotEmpty() ? l->getName() : l->getText())
                    << ":" << describe ({ f.getHeight(), f.isBold() });
        }
        check (off.isEmpty(),
               "R5.26 " + who + " wear the app's type",
               off.isEmpty() ? describe (expected) : off.trim());
    };

    {
        auto mc = std::make_unique<MainComponent> (true);
        auto& root = *mc;
        mc->setSize (1280, 800);

        // The sections' labels: the amplitude tables', the sequences' and the
        // mixer's.
        checkLabelsType ("the window's section labels",
                         {
                             dynamic_cast<juce::Label*> (findByName (root, "ampTableLab")),
                             dynamic_cast<juce::Label*> (findByName (root, "seqLab"))
                         },
                         section);

        checkLabelsType ("the window's small labels",
                         {
                             dynamic_cast<juce::Label*> (findByName (root, "channelLab")),
                             dynamic_cast<juce::Label*> (findByName (root, "samplePitchLab"))
                         },
                         smallBold);

        // The hints and the status line.
        checkLabelsType ("the window's hints",
                         {
                             dynamic_cast<juce::Label*> (findByName (root, "matHintLab")),
                             dynamic_cast<juce::Label*> (findByName (root, "kbdHintLab")),
                             dynamic_cast<juce::Label*> (findByName (root, "statusLab"))
                         },
                         hint);

        // The MIDI and OSC settings' headings, and the transport's time.
        checkLabelsType ("the window's headings",
                         {
                             dynamic_cast<juce::Label*> (findByName (root, "midiSectionLab")),
                             dynamic_cast<juce::Label*> (findByName (root, "oscSectionLab")),
                             dynamic_cast<juce::Label*> (findByName (root, "timeLab"))
                         },
                         heading);

        // The OSC settings' labels.
        checkLabelsType ("the window's OSC labels",
                         {
                             dynamic_cast<juce::Label*> (findByName (root, "oscPortLab")),
                             dynamic_cast<juce::Label*> (findByName (root, "oscGroupLab")),
                             dynamic_cast<juce::Label*> (findByName (root, "oscMcPortLab"))
                         },
                         section);

        checkLabelsType ("the window's OSC status label",
                         { dynamic_cast<juce::Label*> (findByName (root, "oscStatusLab")) },
                         body);
    }

    {
        // The panels' own labels.
        ChannelPanel ch;
        checkLabelsType ("the mixer's gain label",
                         { findUnnamedLabel (ch, "Gain") },
                         small);

        GroupPanel gp;
        checkLabelsType ("the group panel's labels",
                         {
                             dynamic_cast<juce::Label*> (findByName (gp, "grpGainLab")),
                             dynamic_cast<juce::Label*> (findByName (gp, "grpTransposeLab"))
                         },
                         small);

        PerformanceView pv;
        checkLabelsType ("the performance view's labels",
                         {
                             findUnnamedLabel (pv, "Page"),
                             findUnnamedLabel (pv, "Tempo")
                         },
                         smallBold);

        SampleExtractPanel se;
        checkLabelsType ("the sample panel's info label",
                         { dynamic_cast<juce::Label*> (findByName (se, "extractInfoLab")) },
                         body);
    }

    // --- the knob's editor ----------------------------------------------------
    {
        Knob knob;
        knob.setBounds (0, 0, 140, 64);

        auto* editor = firstTextEditor (knob);
        const bool ok = editor != nullptr
                     && editor->getFont().getHeight() == smallBold.height
                     && editor->getFont().isBold() == smallBold.bold;
        check (ok,
               "R5.26 the knob's editor wears the app's type",
               editor == nullptr ? juce::String ("missing")
                                 : describe ({ editor->getFont().getHeight(),
                                               editor->getFont().isBold() }));
    }

    // --- the look and feel's type ---------------------------------------------
    // The buttons' and the toggles' fonts are the app's design sizes, scaled
    // by the layout's scale; the combo box's font is the button's; the label's
    // font is the label's own size, scaled.
    {
        upic::UpicLookAndFeel laf;
        laf.uiScale = 1.0f;

        check (laf.buttonFont().getHeight() == interactive.height,
               "R5.26 the button's font is the app's interactive step",
               juce::String (laf.buttonFont().getHeight(), 1) + " px");

        check (laf.toggleFont().getHeight() == interactive.height,
               "R5.26 the toggle's font is the app's interactive step",
               juce::String (laf.toggleFont().getHeight(), 1) + " px");

        juce::ComboBox box;
        box.setBounds (0, 0, 120, 20);
        check (laf.getComboBoxFont (box).getHeight() == laf.buttonFont().getHeight(),
               "R5.26 the combo box's font is the button's font",
               juce::String (laf.getComboBoxFont (box).getHeight(), 1) + " px");

        juce::Label label;
        label.setFont (juce::Font (juce::FontOptions (12.0f)));
        check (laf.getLabelFont (label).getHeight() == 12.0f,
               "R5.26 the label's font follows the layout's scale",
               juce::String (laf.getLabelFont (label).getHeight(), 1) + " px");
    }

    // --- the score view bar's type --------------------------------------------
    {
        ScoreViewBar bar;
        bar.setLayoutScale (1.0f);

        check (bar.readoutLab.getFont().getHeight() == smallBold.height
               && bar.readoutLab.getFont().isBold() == smallBold.bold,
               "R5.26 the score view bar's readout wears the app's type",
               describe ({ bar.readoutLab.getFont().getHeight(),
                           bar.readoutLab.getFont().isBold() }));

        check (bar.timeEdit.getFont().getHeight() == small.height
               && bar.timeEdit.getFont().isBold() == small.bold,
               "R5.26 the score view bar's fields wear the app's type",
               describe ({ bar.timeEdit.getFont().getHeight(),
                           bar.timeEdit.getFont().isBold() }));
    }

    // --- the knob's caption ---------------------------------------------------
    // The knob's caption wears the app's design size; the value's pill below
    // it wears a size of its own (a fraction of the pill's height), and that
    // one stays with the knob.
    {
        Knob knob;
        knob.setCellCaption ("Gain");
        knob.setBounds (0, 0, 140, 32);
        const auto actual = typeOf (knob);
        check (! actual.empty() && actual.front() == knobCaption,
               "R5.26 the knob's caption wears the app's type",
               describe (actual));
    }

    // --- the score canvas' type -----------------------------------------------
    // The canvas draws the grid's labels, the arcs' tags and the two hint
    // lines, each in its own step.
    {
        ScoreEditor ed;
        upic::Page page;
        page.durationSec = 8.0;
        std::vector<upic::Waveform> waves;
        waves.emplace_back (7, "Red", juce::Colours::red);
        upic::Arc arc;
        arc.id = 1;
        arc.mode = 0;
        arc.waveformId = 7;
        arc.points = { { 2.0, 300.0 } };
        page.arcs.push_back (arc);
        double playhead = 0.0;
        juce::CriticalSection lock;
        ed.setModelLock (&lock);
        ed.bind (&page, &waves, &playhead, nullptr);
        ed.setSize (800, 400);

        ed.setShowGrid (true);
        checkType (ed, { scoreLabel, arcTag, smallBold, scoreLabel },
                   "the score canvas");

        ed.setShowGrid (false);
        checkType (ed, { arcTag, smallBold, scoreLabel },
                   "the score canvas without the grid");
    }

    // --- one type scale -------------------------------------------------------
    // The steps are apart: two steps that could not be told apart are not two
    // steps of a scale.
    {
        const std::vector<Type> scale = { arcTag, columnHeader, caption, scoreLabel, knobCaption,
                                          small, smallBold, body, section, hint,
                                          warningCaption, heading, title, interactive,
                                          warningTitle, primary };

        bool apart = true;
        for (size_t i = 0; i < scale.size(); ++i)
            for (size_t j = i + 1; j < scale.size(); ++j)
                if (scale[i] == scale[j])
                    apart = false;

        check (apart, "R5.26 the app's type scale has no two steps alike",
               juce::String (scale.size()) + " steps");
    }

    // ... and the two weights are told apart: the same size, in bold and in
    // plain, is two steps and not one.
    {
        const std::vector<Type> scale = { arcTag, columnHeader, caption, scoreLabel, knobCaption,
                                          small, smallBold, body, section, hint,
                                          warningCaption, heading, title, interactive,
                                          warningTitle, primary };

        int both = 0;
        for (size_t i = 0; i < scale.size(); ++i)
            for (size_t j = i + 1; j < scale.size(); ++j)
                if (scale[i].height == scale[j].height && scale[i].bold != scale[j].bold)
                    ++both;

        check (both > 0, "R5.26 the app's type scale tells its two weights apart",
               juce::String (both) + " pairs");
    }

    // --- the theme, against the app ------------------------------------------
    // The edge holds the type scale; the app paints with it. These checks
    // read the app's type and the theme's steps and say that they are one.
    {
        const auto& look = upic::type_theme::look();
        auto stepOf = [] (const upic::TypeStep& s) { return Type { s.size, s.bold }; };

        // A panel's type is the theme's, step for step.
        auto checkThemeType = [&] (juce::Component& c, const std::vector<Type>& expected,
                                   const juce::String& who)
        {
            const auto actual = typeOf (c);
            check (actual == expected,
                   "R5.26 " + who + " paints the theme's type",
                   describe (actual) + (actual == expected ? juce::String()
                                                           : juce::String (" (expected ")
                                                             + describe (expected) + ")"));
        };

        {
            AmpTableEditor ed;
            std::vector<upic::Envelope> bank (1);
            bank[0].name = "R5.26";
            bank[0].points = { { 0.0f, 0.0f }, { 0.5f, 0.5f }, { 1.0f, 1.0f } };
            ed.setBank (bank, std::vector<int> (1, 0), 0);
            ed.setBounds (0, 0, 1280, 800);
            checkThemeType (ed, { stepOf (look.title), stepOf (look.body), stepOf (look.caption) },
                            "the amplitude table editor");
        }

        {
            ArcListPanel panel;
            std::vector<ArcListPanel::Row> rows;
            ArcListPanel::Row head;
            head.kind = ArcListPanel::Row::group;
            head.title = "OSC  (1)";
            head.colour = juce::Colour (0xff64d2ff);
            rows.push_back (head);
            panel.setRows (rows);
            panel.setBounds (0, 0, 600, 620);
            checkThemeType (panel, { stepOf (look.columnHeader), stepOf (look.section) },
                            "the arc list");
        }

        {
            ScoreEditor ed;
            upic::Page page;
            page.durationSec = 8.0;
            std::vector<upic::Waveform> waves;
            waves.emplace_back (7, "Red", juce::Colours::red);
            upic::Arc arc;
            arc.id = 1;
            arc.mode = 0;
            arc.waveformId = 7;
            arc.points = { { 2.0, 300.0 } };
            page.arcs.push_back (arc);
            double playhead = 0.0;
            juce::CriticalSection lock;
            ed.setModelLock (&lock);
            ed.bind (&page, &waves, &playhead, nullptr);
            ed.setSize (800, 400);
            ed.setShowGrid (true);
            checkThemeType (ed, { stepOf (look.scoreLabel), stepOf (look.arcTag),
                                  stepOf (look.smallBold), stepOf (look.scoreLabel) },
                            "the score canvas");
        }

        // The labels wear the theme's steps too.
        {
            auto mc = std::make_unique<MainComponent> (true);
            auto& root = *mc;
            mc->setSize (1280, 800);

            auto wears = [&] (juce::Label* l, const upic::TypeStep& s)
            {
                return l != nullptr && l->getFont().getHeight() == s.size
                                    && l->getFont().isBold() == s.bold;
            };

            check (wears (dynamic_cast<juce::Label*> (findByName (root, "ampTableLab")), look.section)
                   && wears (dynamic_cast<juce::Label*> (findByName (root, "seqLab")), look.section),
                   "R5.26 the window's section labels wear the theme's section",
                   describe (stepOf (look.section)));

            check (wears (dynamic_cast<juce::Label*> (findByName (root, "matHintLab")), look.hint)
                   && wears (dynamic_cast<juce::Label*> (findByName (root, "statusLab")), look.hint),
                   "R5.26 the window's hints wear the theme's hint",
                   describe (stepOf (look.hint)));

            check (wears (dynamic_cast<juce::Label*> (findByName (root, "midiSectionLab")), look.heading)
                   && wears (dynamic_cast<juce::Label*> (findByName (root, "timeLab")), look.heading),
                   "R5.26 the window's headings wear the theme's heading",
                   describe (stepOf (look.heading)));
        }

        // The look and feel's controls wear the theme's design sizes.
        {
            upic::UpicLookAndFeel laf;
            laf.uiScale = 1.0f;

            check (laf.buttonFont().getHeight() == look.interactive.size,
                   "R5.26 the button's font is the theme's interactive step",
                   juce::String (laf.buttonFont().getHeight(), 1) + " px");

            check (laf.toggleFont().getHeight() == look.interactive.size,
                   "R5.26 the toggle's font is the theme's interactive step",
                   juce::String (laf.toggleFont().getHeight(), 1) + " px");
        }

        // The theme's steps are apart, and they are the app's steps.
        {
            const std::vector<Type> steps = {
                stepOf (look.title), stepOf (look.warningTitle), stepOf (look.warningCaption),
                stepOf (look.heading), stepOf (look.section), stepOf (look.body),
                stepOf (look.hint), stepOf (look.small), stepOf (look.smallBold),
                stepOf (look.caption), stepOf (look.scoreLabel), stepOf (look.knobCaption),
                stepOf (look.columnHeader), stepOf (look.arcTag), stepOf (look.interactive),
                stepOf (look.primary) };

            bool apart = true;
            for (size_t i = 0; i < steps.size(); ++i)
                for (size_t j = i + 1; j < steps.size(); ++j)
                    if (steps[i] == steps[j])
                        apart = false;

            check (apart, "R5.26 the theme's type steps are all apart",
                   juce::String (steps.size()) + " steps");
        }
    }
}
