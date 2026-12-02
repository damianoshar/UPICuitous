#include "GuerreroWorkbench.h"

#if GUERRERO_INTEGRATION

#include "CardTheme.h"
#include "TypeTheme.h"

#include "guerrero/core/RhythmicRealization.h"

#include <cstring>

namespace upic
{
    namespace
    {
        bool parseKnots (const juce::String& text, std::vector<guerrero::CurveKnot>& knots,
                         juce::String& error)
        {
            knots.clear();
            const auto lines = juce::StringArray::fromLines (text);

            for (const auto& line : lines)
            {
                const auto trimmed = line.trim();
                if (trimmed.isEmpty())
                    continue;

                juce::StringArray tokens;
                tokens.addTokens (trimmed, " ,\t", "");
                tokens.removeEmptyStrings();

                if (tokens.size() < 3)
                {
                    error = "a knot line needs time, log2(Hz) and amplitude";
                    return false;
                }

                auto isNumber = [] (const juce::String& s)
                {
                    return s.isNotEmpty() && s.containsOnly ("0123456789+-.eE");
                };
                if (! isNumber (tokens[0]) || ! isNumber (tokens[1]) || ! isNumber (tokens[2])
                    || (tokens.size() > 3 && ! isNumber (tokens[3])))
                {
                    error = "a knot line has a value that is not a number";
                    return false;
                }

                guerrero::CurveKnot knot;
                knot.time = tokens[0].getDoubleValue();
                knot.log2Hz = tokens[1].getDoubleValue();
                knot.amplitude = tokens[2].getDoubleValue();
                knot.flags = tokens.size() > 3 ? (uint32_t) tokens[3].getIntValue() : 0;

                if (! std::isfinite (knot.time) || ! std::isfinite (knot.log2Hz)
                    || ! std::isfinite (knot.amplitude))
                {
                    error = "a knot value is not a finite number";
                    return false;
                }

                knots.push_back (knot);
            }

            if (knots.empty())
            {
                error = "the curve needs at least one knot";
                return false;
            }
            return true;
        }
    }

    const char* GuerreroWorkbench::tabName (int index) noexcept
    {
        static const char* const names[kTabCount] =
            { "Geometry", "Rhythm", "Voices", "Masses", "Form" };

        return (index >= 0 && index < kTabCount) ? names[index] : "";
    }

    GuerreroWorkbench::Status GuerreroWorkbench::statusFor (const GuerreroDocument& document,
                                                           int staleArcs)
    {
        Status s;

        if (! document.hasDocument())
        {
            s.document = "Document: no Guerrero composition loaded "
                         "(File > Load Guerrero composition...)";
        }
        else
        {
            const auto& c = document.composition();
            s.document = "Document: " + juce::String ((int) c.envelopes.size()) + " envelope(s), "
                       + juce::String ((int) c.seeds.size()) + " seed(s), "
                       + juce::String ((int) c.threads.size()) + " thread(s), "
                       + juce::String ((int) c.events.size()) + " event(s), "
                       + juce::String ((int) c.masses.size()) + " mass(es), "
                       + juce::String ((int) c.sections.size()) + " section(s)"
                       + " | revision " + juce::String ((juce::int64) document.revision())
                       + " | identity " + juce::String (document.identity());
        }

        s.projection = staleArcs > 0
            ? "Projection: " + juce::String (staleArcs)
              + " stale arc(s) - re-bake from the File menu"
            : "Projection: no stale arcs on this page";

        return s;
    }

    GuerreroWorkbench::GuerreroWorkbench()
    {
        title.setText ("Guerrero workbench", juce::dontSendNotification);
        title.setFont (upic::type_theme::font (upic::type_theme::look().warningTitle));
        title.setColour (juce::Label::textColourId, juce::Colour (0xffe8e8f0));
        addAndMakeVisible (title);

        for (int i = 0; i < kTabCount; ++i)
        {
            tabs[i].setButtonText (tabName (i));
            tabs[i].setClickingTogglesState (true);
            tabs[i].setRadioGroupId (0x6775a1);
            tabs[i].onClick = [this, i] { setTab (i); };
            addAndMakeVisible (tabs[i]);
        }

        placeholder.setJustificationType (juce::Justification::centred);
        placeholder.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        placeholder.setColour (juce::Label::textColourId, juce::Colour (0xffa8a8b4));
        addAndMakeVisible (placeholder);

        documentLine.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        documentLine.setColour (juce::Label::textColourId, juce::Colour (0xffc8c8d0));
        addAndMakeVisible (documentLine);

        projectionLine.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        projectionLine.setColour (juce::Label::textColourId, juce::Colour (0xffc8c8d0));
        addAndMakeVisible (projectionLine);

        closeButton.setButtonText ("Close");
        closeButton.onClick = [this] { if (onClose != nullptr) onClose(); };
        addAndMakeVisible (closeButton);

        // Geometry.
        curveBox.setTextWhenNothingSelected ("No curve selected");
        addAndMakeVisible (curveBox);

        knotsEditor.setMultiLine (true, true);
        knotsEditor.setReturnKeyStartsNewLine (true);
        knotsEditor.setFont (juce::Font (juce::FontOptions (14.0f).withName (
            juce::Font::getDefaultMonospacedFontName())));
        knotsEditor.setText ("0 7.7 1");
        addAndMakeVisible (knotsEditor);

        applyKnotsButton.setButtonText ("Apply knots");
        applyKnotsButton.onClick = [this]
        {
            juce::String error;
            if (! applyKnots (curveBox.getSelectedItemIndex(), knotsEditor.getText(), error))
            {
                errorLabel.setText (error, juce::dontSendNotification);
                return;
            }
            errorLabel.setText ("Applied", juce::dontSendNotification);
        };
        addAndMakeVisible (applyKnotsButton);

        errorLabel.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        errorLabel.setColour (juce::Label::textColourId, juce::Colour (0xffd08080));
        addAndMakeVisible (errorLabel);

        // Rhythm.
        threadBox.setTextWhenNothingSelected ("No thread selected");
        addAndMakeVisible (threadBox);

        gridEditor.setMultiLine (false);
        gridEditor.setText ("5 6 7 8");
        gridEditor.setTooltip ("Four subdivisions, each 5-8");
        addAndMakeVisible (gridEditor);

        yacenteEditor.setMultiLine (false);
        yacenteEditor.setText ("3 2");
        yacenteEditor.setTooltip ("The yacente counts, e.g. 3 2");
        addAndMakeVisible (yacenteEditor);

        repeatEditor.setMultiLine (false);
        repeatEditor.setText ("3");
        repeatEditor.setTooltip ("Repeated material: repeats per event (0 = the rhythmic units)");
        addAndMakeVisible (repeatEditor);

        previewButton.setButtonText ("Preview");
        previewButton.onClick = [this]
        {
            previewText.setText (previewRhythmAndMaterials (
                                     threadBox.getSelectedItemIndex(),
                                     gridEditor.getText(), yacenteEditor.getText(),
                                     repeatEditor.getText().getIntValue()),
                                 juce::dontSendNotification);
        };
        addAndMakeVisible (previewButton);

        previewText.setMultiLine (true);
        previewText.setReadOnly (true);
        previewText.setFont (juce::Font (juce::FontOptions (14.0f).withName (
            juce::Font::getDefaultMonospacedFontName())));
        addAndMakeVisible (previewText);

        setWantsKeyboardFocus (true);
        setTab (0);
    }

    void GuerreroWorkbench::setDocument (GuerreroDocument* newDocument)
    {
        document = newDocument;
        refreshFromDocument();
    }

    void GuerreroWorkbench::refreshFromDocument()
    {
        curveBox.clear (juce::dontSendNotification);
        threadBox.clear (juce::dontSendNotification);

        if (document == nullptr || ! document->hasDocument())
            return;

        const auto& c = document->composition();
        int index = 0;
        for (const auto& e : c.envelopes)
            curveBox.addItem ("Envelope " + juce::String (e.id), ++index);
        for (const auto& s : c.seeds)
            curveBox.addItem ("Seed " + juce::String (s.id), ++index);
        for (const auto& t : c.threads)
            curveBox.addItem ("Thread " + juce::String (t.id), ++index);

        for (size_t i = 0; i < c.threads.size(); ++i)
            threadBox.addItem ("Thread " + juce::String (c.threads[i].id), (int) i + 1);

        if (curveBox.getNumItems() > 0)
        {
            curveBox.setSelectedItemIndex (0, juce::dontSendNotification);
            juce::String text;
            for (const auto& k : c.envelopes.empty() ? std::vector<guerrero::CurveKnot>{}
                                                     : c.envelopes[0].knots)
                text << juce::String (k.time) << " " << juce::String (k.log2Hz)
                     << " " << juce::String (k.amplitude) << "\n";
            knotsEditor.setText (text.trimEnd(), juce::dontSendNotification);
        }
        if (threadBox.getNumItems() > 0)
            threadBox.setSelectedItemIndex (0, juce::dontSendNotification);
    }

    juce::String GuerreroWorkbench::curveListText() const
    {
        if (document == nullptr || ! document->hasDocument())
            return {};

        const auto& c = document->composition();
        juce::StringArray parts;
        for (const auto& e : c.envelopes) parts.add ("Envelope " + juce::String (e.id));
        for (const auto& s : c.seeds) parts.add ("Seed " + juce::String (s.id));
        for (const auto& t : c.threads) parts.add ("Thread " + juce::String (t.id));
        return parts.joinIntoString (" | ");
    }

    bool GuerreroWorkbench::applyKnots (int curveIndex, const juce::String& text,
                                        juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }

        std::vector<guerrero::CurveKnot> knots;
        if (! parseKnots (text, knots, error))
            return false;

        std::string failure;
        const bool ok = document->editComposition (
            [curveIndex, &knots] (guerrero::Composition& c, std::string& why)
            {
                int index = 0;
                for (auto& e : c.envelopes)
                    if (index++ == curveIndex) { e.knots = knots; return true; }
                for (auto& s : c.seeds)
                    if (index++ == curveIndex) { s.knots = knots; return true; }
                for (auto& t : c.threads)
                    if (index++ == curveIndex) { t.knots = knots; return true; }

                why = "the curve no longer exists";
                return false;
            },
            failure);

        if (! ok)
        {
            error = juce::String (failure);
            return false;
        }

        refreshFromDocument();
        if (onDocumentEdited != nullptr)
            onDocumentEdited();
        return true;
    }

    juce::String GuerreroWorkbench::previewRhythmAndMaterials (
        int threadIndex, const juce::String& gridText, const juce::String& yacenteText,
        int repeatCount)
    {
        if (document == nullptr || ! document->hasDocument())
            return "Resultant: no Guerrero composition is loaded";

        const auto& c = document->composition();
        if (threadIndex < 0 || threadIndex >= (int) c.threads.size())
            return "Resultant: no thread selected";
        if (c.threads[(size_t) threadIndex].voiceId == 0)
            return "Resultant: the thread has no voice assignment "
                   "(set one in the Voices tab)";

        juce::StringArray gridTokens;
        gridTokens.addTokens (gridText, " ,\t", "");
        gridTokens.removeEmptyStrings();
        if (gridTokens.size() != 4)
            return "Resultant: the grid needs four subdivisions (5-8)";

        guerrero::RhythmGrid grid;
        grid.voiceId = c.threads[(size_t) threadIndex].voiceId;
        guerrero::RhythmGrid::MeasureGrid measure;
        measure.measure = 0;
        for (const auto& token : gridTokens)
        {
            const int n = token.getIntValue();
            if (n < 5 || n > 8)
                return "Resultant: a subdivision is outside 5-8";
            measure.subdivisions.push_back ((uint32_t) n);
        }
        grid.measures.push_back (measure);

        juce::StringArray yacenteTokens;
        yacenteTokens.addTokens (yacenteText, " ,\t", "");
        yacenteTokens.removeEmptyStrings();
        guerrero::DurationSequence sequence;
        sequence.selectionPolicy = guerrero::DurationSelectionPolicy::Explicit;
        for (const auto& token : yacenteTokens)
        {
            const int units = token.getIntValue();
            if (units < 1)
                return "Resultant: a yacente count must be at least 1";
            sequence.durations.push_back ({ (uint32_t) units });
        }
        if (sequence.durations.empty())
            return "Resultant: the yacente sequence is empty";

        guerrero::RhythmicRealizationOptions options;
        options.firstEventId = 1;
        options.pitchCalibration = { 180.0, 72 };
        options.instrumentRange = { 0, 127, guerrero::InstrumentRangePolicy::Rest };

        const auto realised = guerrero::realizeThreadToEvents (
            c, c.threads[(size_t) threadIndex].id, grid, sequence, options);

        if (! realised.success)
            return "Resultant: " + juce::String (realised.error);

        auto count = [&realised] (guerrero::MaterialType kind, int repeats)
        {
            guerrero::MaterialBehaviourOptions o;
            o.kind = kind;
            o.repeatCount = repeats;
            const auto r = guerrero::applyMaterialBehaviour (realised.events, o);
            return r.success ? (int) r.events.size() : -1;
        };

        juce::String text;
        text << "Resultant: " << (int) realised.events.size() << " event(s)\n"
             << "counterpoint: " << count (guerrero::MaterialType::Counterpoint, 0)
             << " event(s)\n"
             << "held: " << count (guerrero::MaterialType::SustainedNotes, 0)
             << " event(s)\n"
             << "repeated (x" << juce::String (juce::jmax (0, repeatCount)) << "): "
             << count (guerrero::MaterialType::RepeatedNotes, repeatCount)
             << " event(s)";
        return text;
    }

    void GuerreroWorkbench::setStatus (Status newStatus)
    {
        status = std::move (newStatus);
        documentLine.setText (status.document, juce::dontSendNotification);
        projectionLine.setText (status.projection, juce::dontSendNotification);
    }

    juce::String GuerreroWorkbench::statusText() const
    {
        return status.document + "\n" + status.projection;
    }

    void GuerreroWorkbench::updatePlaceholder()
    {
        static const char* const planned[kTabCount] =
        {
            "",   // Geometry: real controls
            "",   // Rhythm: real controls
            "Voices - A3 transforms and send-to-voices (planned: M3)",
            "Masses - A5 references, scaling and the realisation preview (planned: M3)",
            "Form - the A6 plan, sections, textures and provenance (planned: M4)"
        };
        placeholder.setText (planned[currentTab], juce::dontSendNotification);
        placeholder.setVisible (currentTab >= 2);
    }

    void GuerreroWorkbench::setTab (int index)
    {
        if (index < 0 || index >= kTabCount)
            return;

        currentTab = index;
        for (int i = 0; i < kTabCount; ++i)
            tabs[i].setToggleState (i == index, juce::dontSendNotification);

        updatePlaceholder();
        resized();
    }

    void GuerreroWorkbench::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colour (0xdd0e0e12));

        const auto panel = getLocalBounds().reduced (24);
        g.setColour (juce::Colour (0xff1c1c22));
        g.fillRoundedRectangle (panel.toFloat(), 8.0f);
        g.setColour (juce::Colour (0xff44444e));
        g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 8.0f, 1.0f);
    }

    void GuerreroWorkbench::layoutGeometry (juce::Rectangle<int> area)
    {
        auto top = area.removeFromTop (28);
        curveBox.setBounds (top.removeFromLeft (juce::jmin (320, top.getWidth() / 2)));
        area.removeFromTop (8);

        auto bottom = area.removeFromBottom (30);
        applyKnotsButton.setBounds (bottom.removeFromRight (130));
        errorLabel.setBounds (bottom);

        knotsEditor.setBounds (area);
    }

    void GuerreroWorkbench::layoutRhythm (juce::Rectangle<int> area)
    {
        auto top = area.removeFromTop (28);
        threadBox.setBounds (top.removeFromLeft (juce::jmin (220, top.getWidth() / 3)));
        top.removeFromLeft (8);
        gridEditor.setBounds (top.removeFromLeft (160));
        top.removeFromLeft (6);
        yacenteEditor.setBounds (top.removeFromLeft (120));
        top.removeFromLeft (6);
        repeatEditor.setBounds (top.removeFromLeft (70));
        top.removeFromLeft (6);
        previewButton.setBounds (top.removeFromLeft (100));

        area.removeFromTop (8);
        previewText.setBounds (area);
    }

    void GuerreroWorkbench::resized()
    {
        auto panel = getLocalBounds().reduced (24);
        panel.reduce (12, 10);

        auto header = panel.removeFromTop (34);
        closeButton.setBounds (header.removeFromRight (88).reduced (0, 4));
        title.setBounds (header);

        auto row = panel.removeFromTop (32);
        const int tabWidth = juce::jmin (130, row.getWidth() / kTabCount);
        for (auto& t : tabs)
            t.setBounds (row.removeFromLeft (tabWidth).reduced (2, 2));

        panel.removeFromTop (8);

        auto statusArea = panel.removeFromBottom (50);
        documentLine.setBounds (statusArea.removeFromTop (24));
        projectionLine.setBounds (statusArea);

        auto content = panel.reduced (12);

        const bool geometry = currentTab == 0;
        const bool rhythm = currentTab == 1;

        curveBox.setVisible (geometry);
        knotsEditor.setVisible (geometry);
        applyKnotsButton.setVisible (geometry);
        errorLabel.setVisible (geometry);

        threadBox.setVisible (rhythm);
        gridEditor.setVisible (rhythm);
        yacenteEditor.setVisible (rhythm);
        repeatEditor.setVisible (rhythm);
        previewButton.setVisible (rhythm);
        previewText.setVisible (rhythm);

        if (geometry) layoutGeometry (content);
        else if (rhythm) layoutRhythm (content);
        else placeholder.setBounds (content);
    }

    bool GuerreroWorkbench::keyPressed (const juce::KeyPress& key)
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey && onClose != nullptr)
        {
            onClose();
            return true;
        }
        return false;
    }
}

#endif // GUERRERO_INTEGRATION
