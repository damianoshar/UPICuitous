#include "ExactValue.h"
#include "GuerreroWorkbench.h"

#if GUERRERO_INTEGRATION

#include "CardTheme.h"
#include "TypeTheme.h"

// P7: the workbench is part of the application now, so it reads the same
// token table as the shell and runs the same caption-tooltip rule.
#include "UiMetrics.h"
#include "UpicButtonIcons.h"
#include "UpicCaptionTooltips.h"
#include "WorkbenchTheme.h"

#include "guerrero/core/RhythmicRealization.h"
#include "guerrero/core/ThreadTransforms.h"
#include "guerrero/core/SoundMassRealization.h"
#include "guerrero/core/FormalPlan.h"
#include "guerrero/core/GenerationProvenance.h"

#include <cmath>
#include <set>
#include <limits>
#include <cstring>
#include <functional>
#include <limits>
#include <map>
#include <utility>
#include <variant>

namespace upic
{
    // P7: the workbench's metrics come from the shared table. The rows, the
    // gaps, the paddings and the action widths are named there; the editors'
    // own widths stay where they are, because they are the content's widths.
    namespace srf = upic::ui_metrics::surfaces;
    namespace met = upic::ui_metrics;

    // P8: the workbench's colours come from the shared token table too.
    namespace wb = upic::workbench_theme;

    namespace
    {
        guerrero::MaterialBehaviourOptions materialOptions (const guerrero::RhythmicMaterialAssignment& assignment)
        {
            guerrero::MaterialBehaviourOptions options;
            options.kind = assignment.kind;
            options.repeatCount = assignment.repeats;
            return options;
        }

        const char* materialLetter (guerrero::MaterialType kind)
        {
            if (kind == guerrero::MaterialType::SustainedNotes)
                return "B";
            if (kind == guerrero::MaterialType::RepeatedNotes)
                return "C";
            return "A";
        }

        juce::String assignedMaterialPreview (const guerrero::RhythmicMaterialAssignment& assignment,
                                              const std::vector<guerrero::MusicalEvent>& events)
        {
            const auto result = guerrero::applyMaterialBehaviour (events, materialOptions (assignment));
            if (! result.success)
                return "Assigned: " + juce::String (result.message);
            return "Assigned (" + juce::String (materialLetter (assignment.kind))
                 + "): " + juce::String ((int) result.events.size()) + " event(s)";
        }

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

    namespace
    {
        bool parseScheduleText (const juce::String& text, guerrero::TextureSchedule& schedule,
                                juce::String& error)
        {
            schedule.segments.clear();
            for (const auto& line : juce::StringArray::fromLines (text))
            {
                const auto trimmed = line.trim();
                if (trimmed.isEmpty())
                    continue;

                juce::StringArray tokens;
                tokens.addTokens (trimmed, " ,\t", "");
                tokens.removeEmptyStrings();

                if (tokens.size() < 3)
                {
                    error = "a schedule line needs texture, measures and group mask";
                    return false;
                }

                guerrero::TextureSegment segment;
                const auto name = tokens[0].toLowerCase();
                if (name == "alpha") segment.texture = guerrero::TextureType::OverlappingMasses;
                else if (name == "beta") segment.texture = guerrero::TextureType::GloballyMonodic;
                else if (name == "gamma") segment.texture = guerrero::TextureType::PolyphonyOfMasses;
                else
                {
                    error = "unknown texture '" + tokens[0] + "'";
                    return false;
                }

                segment.measures = (uint32_t) juce::jmax (0, tokens[1].getIntValue());
                segment.groupMask = (uint32_t) tokens[2].getLargeIntValue();

                for (int i = 3; i < tokens.size(); ++i)
                {
                    const auto part = tokens[i];
                    const int colon = part.indexOfChar (':');
                    if (colon <= 0)
                    {
                        error = "a placement must be mass:group";
                        return false;
                    }

                    guerrero::MassPlacement placement;
                    placement.massId = (guerrero::MassId) part.substring (0, colon).getLargeIntValue();
                    placement.groupIndex = (uint32_t) part.substring (colon + 1).getIntValue();
                    segment.masses.push_back (placement);
                }

                schedule.segments.push_back (std::move (segment));
            }

            if (schedule.segments.empty())
            {
                error = "the schedule has no segments";
                return false;
            }
            return true;
        }

        juce::String formatMeters (const guerrero::Composition& c)
        {
            juce::String s;
            for (const auto& m : c.meters)
                s << (int) m.measure + 1 << " " << (int) m.numerator << " "
                  << (int) m.denominator << "\n";
            return s;
        }

        juce::String formatPhrases (const guerrero::Composition& c)
        {
            juce::String s;
            for (const auto& p : c.phrases)
            {
                s << (int) p.id << " "
                  << (p.kind == guerrero::PhraseKind::Architectural
                          ? "architectural" : "articulation")
                  << " " << (int) p.startMeasure + 1 << " "
                  << (int) p.endMeasure << " " << juce::String (p.name) << "\n";
            }
            return s;
        }

        juce::String formatGrids (const guerrero::Composition& c)
        {
            juce::String s;
            for (const auto& g : c.rhythmGrids)
                for (const auto& m : g.measures)
                {
                    s << (int) g.voiceId << " " << (int) m.measure + 1;
                    for (const auto sub : m.subdivisions)
                        s << " " << (int) sub;
                    s << "\n";
                }
            return s;
        }

        juce::String formatSegment (const guerrero::Segmentation& seg)
        {
            auto name = juce::String (seg.name);
            if (seg.encapsulationSource)
            {
                name = name.replaceCharacters (" ,\t\r\n", "_____");
                if (name.isEmpty())
                    name = "encapsulation";
            }
            juce::String s;
            s << juce::String (seg.id) << " " << name << " "
              << (seg.relationship == guerrero::SegmentationRelationship::EqualMesh
                      ? "equalmesh" : "proportional")
              << " " << (int) seg.slotCount << " "
              << juce::String (seg.sourceStart.toDouble(), 6) << " "
              << juce::String (seg.sourceDuration.toDouble(), 6) << " "
              << juce::String (seg.destinationStart.toDouble(), 6) << " "
              << juce::String (guerrero::resolvedDestinationDuration (seg)
                                   .toDouble(), 6);
            for (const auto voice : seg.sourceVoices)
                s << " " << (int) voice;
            return s;
        }

        juce::String formatSegments (const guerrero::Composition& c)
        {
            juce::String s;
            for (const auto& seg : c.segmentations)
                s << formatSegment (seg) << "\n";
            return s;
        }

        bool parseEventFields (const juce::String& text, guerrero::MusicalEvent& event,
                               juce::String& error, bool grace = false)
        {
            juce::StringArray tokens;
            tokens.addTokens (text, " ,\t", "");
            tokens.removeEmptyStrings();

            if (tokens.size() < 4)
            {
                error = "an event needs start, duration, pitch (or rest) and dynamics "
                        "[, optional articulation and flags, then chord pitches]";
                return false;
            }

            auto isNumber = [] (const juce::String& s)
            {
                return s.isNotEmpty() && s.containsOnly ("0123456789+-.eE");
            };
            if (! isNumber (tokens[0]) || ! isNumber (tokens[1])
                || ! isNumber (tokens[3]))
            {
                error = "an event field is not a number";
                return false;
            }

            const double start = tokens[0].getDoubleValue();
            const double duration = tokens[1].getDoubleValue();
            if (start < 0.0 || duration < 0.0)
            {
                error = "the event start and duration must be non-negative";
                return false;
            }

            if (tokens[2].toLowerCase() == "rest")
                event.pitch.reset();
            else
                event.pitch = guerrero::QuarterTonePitch{ tokens[2].getIntValue() };

            event.startTime = guerrero::RationalBeatTime (
                (int64_t) std::llround (start * 1.0e6), 1000000);
            event.duration = guerrero::RationalBeatTime (
                (int64_t) std::llround (duration * 1.0e6), 1000000);
            event.dynamics = juce::jlimit (0.0, 1.0, tokens[3].getDoubleValue());

            // The model's persisted technique slots: articulation is
            // the per-event technique bitfield, flags the event's own bits.
            if (tokens.size() > 4)
            {
                if (! isNumber (tokens[4]))
                {
                    error = "the articulation is not a number";
                    return false;
                }
                event.articulation = (std::uint32_t) juce::jmax (0, tokens[4].getIntValue());
            }
            if (tokens.size() > 5)
            {
                if (! isNumber (tokens[5]))
                {
                    error = "the flags are not a number";
                    return false;
                }
                event.flags = (std::uint32_t) juce::jmax (0, tokens[5].getIntValue());
            }
            if (grace ? (! upic::exactlyEqual (duration, 0.0) || event.isRest()) : upic::exactlyEqual (duration, 0.0))
            {
                error = "a grace note needs pitch and zero duration; other events need positive duration";
                return false;
            }
            if (grace)
                event.notationFlags = guerrero::MusicalEvent::kFlagGraceNote;

            // Optional chord pitches follow the technique slots and are
            // ascending quarter tones above the primary pitch.
            for (int i = 6; i < tokens.size(); ++i)
            {
                if (! isNumber (tokens[i]))
                {
                    error = "a chord pitch is not a number";
                    return false;
                }
                event.chord.push_back (
                    guerrero::QuarterTonePitch{tokens[i].getIntValue()});
            }
            if (! event.chord.empty())
            {
                if (! event.pitch.has_value())
                {
                    error = "a rest cannot carry chord pitches";
                    return false;
                }
                int previous = event.pitch->value;
                for (const auto& chordPitch : event.chord)
                {
                    if (chordPitch.value <= previous)
                    {
                        error = "chord pitches must ascend above the primary pitch";
                        return false;
                    }
                    previous = chordPitch.value;
                }
            }

            if (! event.startTime.isValid() || ! event.duration.isValid())
            {
                error = "the event span is not representable";
                return false;
            }
            return true;
        }

        juce::String scheduleText (const guerrero::TextureSchedule& schedule)
        {
            juce::String text;
            for (const auto& segment : schedule.segments)
            {
                const char* name = segment.texture == guerrero::TextureType::GloballyMonodic ? "beta"
                                 : segment.texture == guerrero::TextureType::PolyphonyOfMasses ? "gamma"
                                 : "alpha";
                text << name << " " << (int) segment.measures << " "
                     << (int) segment.groupMask;
                for (const auto& placement : segment.masses)
                    text << " " << juce::String ((juce::int64) placement.massId)
                         << ":" << (int) placement.groupIndex;
                text << "\n";
            }
            return text.trimEnd();
        }

        juce::String formatDecimal (double value)
        {
            auto s = juce::String (value, 9);
            if (s.containsChar ('.'))
            {
                while (s.endsWithChar ('0'))
                    s = s.dropLastCharacters (1);
                if (s.endsWithChar ('.'))
                    s = s.dropLastCharacters (1);
            }
            if (s == "-0")
                s = "0";
            return s.isEmpty() ? juce::String ("0") : s;
        }

        juce::String validateGridToken (const juce::String& text)
        {
            const auto t = text.trim();
            if (t.isEmpty() || ! t.containsOnly ("0123456789"))
                return "a grid field is not a number";
            const int n = t.getIntValue();
            if (n < 4 || n > 32)
                return "a subdivision is outside 4-32";
            return {};
        }

        juce::String validateYacenteToken (const juce::String& text)
        {
            const auto t = text.trim();
            const int colon = t.indexOfChar (':');
            const auto unitsText = colon >= 0 ? t.substring (0, colon) : t;
            if (unitsText.isEmpty() || ! unitsText.containsOnly ("0123456789")
                || unitsText.getIntValue() < 1)
                return "a yacente count must be at least 1";
            if (colon >= 0)
            {
                const auto weightText = t.substring (colon + 1).trim();
                char* end = nullptr;
                const auto utf8 = weightText.toRawUTF8();
                const double weight = std::strtod (utf8, &end);
                if (weightText.isEmpty() || end == utf8 || *end != 0
                    || ! std::isfinite (weight) || weight < 0.0)
                    return "a yacente weight must be a non-negative number";
            }
            return {};
        }

        void layoutControlRow (
            juce::Rectangle<int> row,
            std::initializer_list<std::pair<juce::Component*, int>> items)
        {
            if (row.isEmpty())
            {
                for (const auto& item : items)
                    if (item.first != nullptr)
                        item.first->setBounds ({});
                return;
            }

            const int gap = upic::ui_metrics::rowGap;
            int total = 0;
            for (const auto& item : items)
                total += juce::jmax (1, item.second);
            const int gaps = items.size() > 1 ? gap * ((int) items.size() - 1) : 0;
            const int available = juce::jmax (0, row.getWidth() - gaps);
            const bool fits = total <= available;

            int remainingWeight = total;
            int remainingAvailable = available;
            bool first = true;
            for (const auto& item : items)
            {
                if (! first)
                    row.removeFromLeft (gap);
                first = false;

                const int weight = juce::jmax (1, item.second);
                const int width = fits ? weight
                                      : (remainingWeight > 0
                                             ? (int) ((juce::int64) remainingAvailable * weight
                                                      / remainingWeight)
                                             : 0);
                remainingAvailable -= width;
                remainingWeight -= weight;
                auto slice = row.removeFromLeft (width);
                if (item.first != nullptr)
                    item.first->setBounds (slice);
            }
        }
    }

    const char* GuerreroWorkbench::tabName (int index) noexcept
    {
        static const char* const names[kTabCount] =
            { "Geometry", "Rhythm", "Voices", "Masses", "Form", "Layers" };

        return (index >= 0 && index < kTabCount) ? names[index] : "";
    }

    GuerreroWorkbench::Status GuerreroWorkbench::statusFor (const GuerreroDocument& document,
                                                           int staleArcs,
                                                           bool frozen,
                                                           const juce::String& autosaveText)
    {
        Status s;

        if (! document.hasDocument())
        {
            s.document = "Document: no Guerrero composition loaded "
                         "(press Load... below)";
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
              + " stale arc(s) - press Re-bake to replace them"
            : "Projection: no stale arcs on this page";

        s.autosave = autosaveText;
        s.staleArcs = staleArcs;
        s.frozen = frozen;
        s.hasDocument = document.hasDocument();
        s.canUndo = document.canUndo();
        s.canRedo = document.canRedo();

        return s;
    }

    GuerreroWorkbench::GuerreroWorkbench()
    {
        title.setText ("Guerrero workbench", juce::dontSendNotification);
        title.setFont (upic::type_theme::font (upic::type_theme::look().warningTitle));
        title.setColour (juce::Label::textColourId, juce::Colour (wb::look().title));
        addAndMakeVisible (title);

        for (int i = 0; i < kTabCount; ++i)
        {
            tabs[i].setButtonText (tabName (i));
            tabs[i].setClickingTogglesState (true);
            tabs[i].setRadioGroupId (0x6775a1);
            tabs[i].onClick = [this, i] { setTab (i); };
            // P7: the workbench's tabs are tabs - the role says so, so the
            // shell's grammar reads them the way it reads its own.
            upic::buttonIcons::declareRole (tabs[i],
                upic::ui_metrics::control_roles::tab);
            addAndMakeVisible (tabs[i]);
        }

        layersText.setMultiLine (true, true);
        layersText.setReadOnly (true);
        layersText.setScrollbarsShown (true);
        layersText.setFont (upic::type_theme::font (upic::type_theme::look().body));
        layersText.setText ("No document.", juce::dontSendNotification);
        addAndMakeVisible (layersText);
        layersRefreshButton.onClick = [this] { refreshFromDocument(); };
        addAndMakeVisible (layersRefreshButton);

        metersTable.setColumns ({
            compositionlab::ui::LabTableColumn::number ("Measure", 0.8f, 44, false, "1"),
            compositionlab::ui::LabTableColumn::number ("Numerator", 0.8f, 44, false, "4"),
            compositionlab::ui::LabTableColumn::number ("Denominator", 0.8f, 44, false, "4")
        });
        phrasesTable.setColumns ({
            compositionlab::ui::LabTableColumn::number ("Id", 0.6f, 36, false, "1"),
            compositionlab::ui::LabTableColumn::choice ("Kind",
                { "architectural", "articulation" }, 1.3f, 84),
            compositionlab::ui::LabTableColumn::number ("Start", 0.7f, 44, false, "1"),
            compositionlab::ui::LabTableColumn::number ("End", 0.7f, 44, false, "1"),
            compositionlab::ui::LabTableColumn::text ("Name", 1.4f, 60, true)
        });
        gridsTable.setColumns ({
            compositionlab::ui::LabTableColumn::number ("Voice", 0.7f, 44, false, "1"),
            compositionlab::ui::LabTableColumn::number ("Measure", 0.8f, 44, false, "1"),
            compositionlab::ui::LabTableColumn::text ("Subdivisions", 2.0f, 90, true)
        });
        gridsTable.setColumnValidator (2, [] (const juce::String& cell)
        {
            juce::StringArray tokens;
            tokens.addTokens (cell, " ,\t", "");
            tokens.removeEmptyStrings();
            if (tokens.isEmpty())
                return juce::String ("a grid line needs subdivisions");
            for (const auto& token : tokens)
            {
                if (! token.containsOnly ("0123456789"))
                    return juce::String ("a grid field is not a number");
                const int value = token.getIntValue();
                if (value < 4 || value > 32)
                    return juce::String ("a grid subdivision is outside 4..32");
            }
            return juce::String();
        });
        segmentsTable.setColumns ({
            compositionlab::ui::LabTableColumn::number ("Id", 0.6f, 34, false, "1"),
            compositionlab::ui::LabTableColumn::text ("Name", 1.0f, 50),
            compositionlab::ui::LabTableColumn::choice ("Relationship",
                { "proportional", "equalmesh" }, 1.3f, 78),
            compositionlab::ui::LabTableColumn::number ("Slots", 0.6f, 36, false, "16"),
            compositionlab::ui::LabTableColumn::number ("Src Start", 0.8f, 44, false, "0"),
            compositionlab::ui::LabTableColumn::number ("Src Dur", 0.8f, 44, false, "2"),
            compositionlab::ui::LabTableColumn::number ("Dst Start", 0.8f, 44, false, "4"),
            compositionlab::ui::LabTableColumn::number ("Dst Dur", 0.8f, 44, false, "2"),
            compositionlab::ui::LabTableColumn::text ("Voices", 0.9f, 54, true)
        });
        segmentsTable.setColumnValidator (8, [] (const juce::String& cell)
        {
            juce::StringArray tokens;
            tokens.addTokens (cell, " ,\t", "");
            tokens.removeEmptyStrings();
            for (const auto& token : tokens)
            {
                if (! token.containsOnly ("0123456789"))
                    return juce::String ("a segment voice is not a number");
                const int voice = token.getIntValue();
                if (voice < 1 || voice > 128)
                    return juce::String ("a segment voice is outside 1..128");
            }
            return juce::String();
        });
        segmentsTable.setTooltip (
            "One typed row per segment: id, name, relationship, slots, source/destination beats and optional voices");
        addAndMakeVisible (metersTable);
        addAndMakeVisible (phrasesTable);
        addAndMakeVisible (gridsTable);
        addAndMakeVisible (segmentsTable);

        auto bindApply = [this] (juce::TextButton& button,
                                 compositionlab::ui::LabTableField& table,
                                 std::function<bool (const juce::String&,
                                                     juce::String&)> apply)
        {
            button.onClick = [this, &table, apply]
            {
                juce::String error;
                if (! table.validate (error))
                {
                    layersResult.setText (error, juce::dontSendNotification);
                    return;
                }
                if (! apply (table.getText(), error))
                {
                    table.setError (error);
                    layersResult.setText (error, juce::dontSendNotification);
                    return;
                }
                table.clearError();
                layersResult.setText ("Applied.", juce::dontSendNotification);
                refreshFromDocument();
                if (onDocumentEdited != nullptr)
                    onDocumentEdited();
            };
            addAndMakeVisible (button);
        };
        bindApply (applyMetersButton, metersTable,
                   [this] (const auto& text, auto& error)
                   { return applyMeters (text, error); });
        bindApply (applyPhrasesButton, phrasesTable,
                   [this] (const auto& text, auto& error)
                   { return applyPhrases (text, error); });
        bindApply (applyGridsButton, gridsTable,
                   [this] (const auto& text, auto& error)
                   { return applyGrids (text, error); });
        bindApply (applySegmentsButton, segmentsTable,
                   [this] (const auto& text, auto& error)
                   { return applySegments (text, error); });

        clearSecondLayerButton.onClick = [this]
        {
            juce::String error;
            if (! clearSecondLayer (error))
            {
                layersResult.setText (error, juce::dontSendNotification);
                return;
            }
            layersResult.setText ("Second layer cleared.",
                                  juce::dontSendNotification);
            refreshFromDocument();
            if (onDocumentEdited != nullptr)
                onDocumentEdited();
        };
        clearReductionsButton.onClick = [this]
        {
            juce::String error;
            if (! clearReductions (error))
            {
                layersResult.setText (error, juce::dontSendNotification);
                return;
            }
            layersResult.setText ("Reduction records cleared.",
                                  juce::dontSendNotification);
            refreshFromDocument();
            if (onDocumentEdited != nullptr)
                onDocumentEdited();
        };
        addAndMakeVisible (clearSecondLayerButton);
        addAndMakeVisible (clearReductionsButton);

        layersResult.setFont (upic::type_theme::font (upic::type_theme::scaled (upic::type_theme::look().small, 11.5f)));
        layersResult.setColour (juce::Label::textColourId,
                                juce::Colour (wb::look().body));
        addAndMakeVisible (layersResult);

        placeholder.setJustificationType (juce::Justification::centred);
        placeholder.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        placeholder.setColour (juce::Label::textColourId, juce::Colour (wb::look().placeholder));
        addAndMakeVisible (placeholder);

        documentLine.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        documentLine.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (documentLine);

        projectionLine.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        projectionLine.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (projectionLine);

        autosaveLine.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        autosaveLine.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (autosaveLine);

        openInLabButton.setName ("workbenchOpenInLabButton");
        openInLabButton.setTooltip (
            "Open in Lab: return to the Composition Lab with this document and history");
        openInLabButton.onClick = [this]
        {
            if (onOpenInLab != nullptr)
                onOpenInLab();
        };
        addAndMakeVisible (openInLabButton);

        closeButton.setButtonText ("Hide");
        closeButton.setTooltip ("Hide the workbench; the shell returns to the full window");
        closeButton.onClick = [this] { if (onClose != nullptr) onClose(); };
        addAndMakeVisible (closeButton);

        // Geometry.
        curveBox.setTextWhenNothingSelected ("No curve selected");
        curveBox.setTooltip ("Curve\nthe envelope, seed or thread whose knots the "
                             "table below edits");
        curveBox.onChange = [this] { loadKnotsForCurve (curveBox.getSelectedItemIndex()); };
        addAndMakeVisible (curveBox);

        knotsTable.setColumns ({
            compositionlab::ui::LabTableColumn::number ("Time", 1.0f, 56, false, "0"),
            compositionlab::ui::LabTableColumn::number ("log2(Hz)", 1.0f, 64, false, "7.7"),
            compositionlab::ui::LabTableColumn::number ("Amplitude", 1.0f, 64, false, "1"),
            compositionlab::ui::LabTableColumn::number ("Flags", 0.8f, 48, true, "")
        });
        knotsTable.setTooltip ("Knots: time (beats), log2(Hz), amplitude and optional flags");
        knotsTable.setText ("0 7.7 1");
        addAndMakeVisible (knotsTable);

        applyKnotsButton.setButtonText ("Apply knots");
        applyKnotsButton.onClick = [this]
        {
            juce::String error;
            if (! applyKnotsFromTable (error))
            {
                errorLabel.setText (error, juce::dontSendNotification);
                return;
            }
            errorLabel.setText ("Applied", juce::dontSendNotification);
        };
        addAndMakeVisible (applyKnotsButton);

        errorLabel.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        errorLabel.setColour (juce::Label::textColourId, juce::Colour (wb::look().error));
        addAndMakeVisible (errorLabel);

        addEnvButton.setButtonText ("Add envelope");
        addEnvButton.onClick = [this] { juce::String e; if (! addCurve (0, e)) errorLabel.setText (e, juce::dontSendNotification); };
        addAndMakeVisible (addEnvButton);

        addSeedButton.setButtonText ("Add seed");
        addSeedButton.onClick = [this] { juce::String e; if (! addCurve (1, e)) errorLabel.setText (e, juce::dontSendNotification); };
        addAndMakeVisible (addSeedButton);

        addThreadButton.setButtonText ("Add thread");
        addThreadButton.onClick = [this] { juce::String e; if (! addCurve (2, e)) errorLabel.setText (e, juce::dontSendNotification); };
        addAndMakeVisible (addThreadButton);

        deleteCurveButton.setButtonText ("Delete curve");
        deleteCurveButton.onClick = [this]
        {
            juce::String e;
            if (! deleteCurve (curveBox.getSelectedItemIndex(), e))
                errorLabel.setText (e, juce::dontSendNotification);
        };
        addAndMakeVisible (deleteCurveButton);

        // Rhythm (structured inputs: grid list, yacente list, repeat/policy/seed).
        threadBox.setTextWhenNothingSelected ("No thread selected");
        // U11: the workbench's pickers carry no caption of their own, so the
        // words a reader gets are the ones the control holds.
        threadBox.setTooltip ("Thread\nwhich thread's grid, yacente and repeat "
                              "the rhythm section works on");
        // The merge composes rather than chooses: upstream's onChange reloads the
        // material assignment (874150d), ours names the preview button the moment a
        // thread is chosen. Either half alone loses one of the two - the assignment
        // display, or the row U11 pins.
        threadBox.onChange = [this]
        {
            loadMaterialAssignment();
            if (auto* c = getDocument(); c != nullptr && c->hasDocument())
                previewButton.setTooltip ("Preview thread realisation and materials");
        };
        addAndMakeVisible (threadBox);

        gridField.setValidator ([] (const juce::String& text)
        {
            return validateGridToken (text);
        });
        gridField.setItems ({ "6", "5", "6", "4" });
        gridField.setTooltip ("Four grid subdivisions (4-32), one beat each");
        addAndMakeVisible (gridField);

        yacenteField.setValidator ([] (const juce::String& text)
        {
            return validateYacenteToken (text);
        });
        yacenteField.setItems ({ "3", "2" });
        yacenteField.setTooltip ("Yacente counts: units or units:weight, e.g. 3 or 3:1");
        addAndMakeVisible (yacenteField);

        repeatField.setValue (3.0, false);
        repeatField.setCaptionWidth (58);
        repeatField.setTooltip ("Repeated material: repeats per event (0 = the rhythmic units). Assign material saves this count.");
        addAndMakeVisible (repeatField);

        durationPolicyField.setOptions ({ "Explicit", "Random", "Weighted" }, 1);
        durationPolicyField.setCaption ("Policy");
        durationPolicyField.setCaptionWidth (48);
        durationPolicyField.setTooltip ("Yacente selection policy");
        addAndMakeVisible (durationPolicyField);

        durationSeedField.setValue (1.0, false);
        durationSeedField.setCaptionWidth (42);
        durationSeedField.setTooltip ("Seed for the Random/Weighted yacente policy");
        addAndMakeVisible (durationSeedField);

        previewButton.setButtonText ("Preview");
        previewButton.onClick = [this]
        {
            if (! commitRhythmFields())
            {
                previewText.setText ("Resultant: " + rhythmFieldsError,
                                     juce::dontSendNotification);
                return;
            }
            previewText.setText (previewRhythmAndMaterials (
                                     threadBox.getSelectedItemIndex(),
                                     gridText(), yacenteText(), repeatCount(),
                                     durationPolicyIndex(), durationSeedField.getText()),
                                 juce::dontSendNotification);
        };
        addAndMakeVisible (previewButton);

        previewText.setMultiLine (true);
        previewText.setReadOnly (true);
        previewText.setFont (juce::Font (juce::FontOptions (14.0f).withName (
            juce::Font::getDefaultMonospacedFontName())));
        addAndMakeVisible (previewText);

#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
        gendynVoice.setName ("Playback voice");
        gendynVoice.setTextWhenNothingSelected ("No score voices");
        const auto assign = [this] (bool enable)
        {
            if (onGendynMaterial)
                voiceResult.setText (onGendynMaterial (gendynVoice.getSelectedId(), enable), juce::dontSendNotification);
        };
        assignGendyn.onClick = [assign] { assign (true); };
        clearGendyn.onClick = [assign] { assign (false); };
        addChildComponent (gendynVoice);
        addChildComponent (assignGendyn);
        addChildComponent (clearGendyn);
#endif
        // Voices (M3).
        voiceBox.setTextWhenNothingSelected ("No thread selected");
        voiceBox.setTooltip ("Thread to transform\nwhich thread the transform "
                             "below is applied to");
        addAndMakeVisible (voiceBox);

        transformField.setOptions ({ "Invert pitch", "Retrograde time",
                                     "Compress pitch", "Scale time",
                                     "Transpose (semitones)" }, 5);
        transformField.setCaption ("Transform");
        transformField.setCaptionWidth (72);
        transformField.onChange = [this] { refreshTransformParamState(); };
        addAndMakeVisible (transformField);

        transformParamAField.setValue (12.0, false);
        transformParamAField.setCaptionWidth (68);
        transformParamAField.setTooltip ("Transform parameter A (center, anchor or semitones)");
        addAndMakeVisible (transformParamAField);

        transformParamBField.setValue (1.0, false);
        transformParamBField.setCaptionWidth (68);
        transformParamBField.setTooltip ("Transform parameter B (pitch or time scale)");
        addAndMakeVisible (transformParamBField);

        applyTransformButton.setButtonText ("Apply transform");
        applyTransformButton.onClick = [this]
        {
            juce::String error;
            if (! commitTransformFields())
            {
                voiceResult.setText (transformFieldsError(),
                                     juce::dontSendNotification);
                return;
            }
            const int kind = juce::jmax (0, transformField.getSelectedId() - 1);
            if (! applyTransform (voiceBox.getSelectedItemIndex(), kind,
                                  transformParamsText(), error))
            {
                voiceResult.setText (error, juce::dontSendNotification);
                return;
            }
            voiceResult.setText ("Transform applied", juce::dontSendNotification);
        };
        addAndMakeVisible (applyTransformButton);

        undoButton.setButtonText ("Undo edit");
        undoButton.onClick = [this]
        {
            juce::String error;
            voiceResult.setText (undoEdit (error) ? "Undone" : error,
                                 juce::dontSendNotification);
        };
        addAndMakeVisible (undoButton);

        voiceResult.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        voiceResult.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (voiceResult);

        seedBox.setTextWhenNothingSelected ("No seed selected");
        seedBox.setTooltip ("Seed\nwhich seed is sent to the voices");
        addAndMakeVisible (seedBox);

        voiceCountField.setValue (4.0, false);
        voiceCountField.setCaptionWidth (58);
        voiceCountField.setTooltip ("How many threads the seed is sent to (1-32)");
        addAndMakeVisible (voiceCountField);

        sendSeedButton.setButtonText ("Send seed to voices");
        sendSeedButton.onClick = [this]
        {
            juce::String e;
            if (! voiceCountField.commit())
            {
                voiceResult.setText (voiceCountField.getValidationError(),
                                     juce::dontSendNotification);
                return;
            }
            voiceResult.setText (sendSeedToVoices (seedBox.getSelectedItemIndex(),
                                                   (int) std::llround (voiceCountField.getValue()), e)
                                     ? "Sent" : e,
                                 juce::dontSendNotification);
        };
        addAndMakeVisible (sendSeedButton);

        // Event editing (A4) - structured fields, no raw line parser.
        eventBox.setTextWhenNothingSelected ("No event selected");
        eventBox.setTooltip ("Event\nwhich event the form below edits");
        eventBox.onChange = [this] { loadEventForm (eventBox.getSelectedItemIndex()); };
        addAndMakeVisible (eventBox);

        eventStartField.setValue (0.0, false);
        eventStartField.setCaptionWidth (44);
        eventDurationField.setValue (1.0, false);
        eventDurationField.setCaptionWidth (56);
        eventPitchMode.setOptions ({ "Pitch", "Rest" }, 1);
        eventPitchMode.setCaption ("Kind");
        eventPitchMode.setCaptionWidth (40);
        eventPitchMode.setTooltip ("Event pitch: a quarter-tone value or a rest");
        eventPitchMode.onChange = [this]
        {
            const bool pitched = eventPitchMode.getSelectedId() == 1;
            eventPitchField.setFieldEnabled (pitched);
            if (! pitched)
                eventChordField.setItems ({});
        };
        eventPitchField.setValue (60.0, false);
        eventPitchField.setCaptionWidth (40);
        eventPitchField.setTooltip ("Quarter-tone pitch");
        eventDynamicsField.setValue (1.0, false);
        eventDynamicsField.setCaptionWidth (60);
        eventDynamicsField.setRange (0.0, 1.0);
        eventArticulationField.setValue (0.0, false);
        eventArticulationField.setCaptionWidth (72);
        eventFlagsField.setValue (0.0, false);
        eventFlagsField.setCaptionWidth (42);
        for (auto* field : { &eventStartField, &eventDurationField,
                             &eventPitchField, &eventDynamicsField,
                             &eventArticulationField, &eventFlagsField })
            addAndMakeVisible (*field);
        addAndMakeVisible (eventPitchMode);

        eventChordField.setValidator ([] (const juce::String& text)
        {
            const auto t = text.trim();
            if (t.isEmpty() || t[0] == '+' || t[0] == '-')
            {
                const auto digits = (t[0] == '+' || t[0] == '-')
                                        ? t.substring (1) : t;
                if (digits.isEmpty() || ! digits.containsOnly ("0123456789"))
                    return juce::String ("a chord pitch is not a number");
                return juce::String();
            }
            if (! t.containsOnly ("0123456789"))
                return juce::String ("a chord pitch is not a number");
            return juce::String();
        });
        eventChordField.setTooltip ("Ascending quarter-tone chord pitches above the primary pitch");
        addAndMakeVisible (eventChordField);

        addEventButton.setButtonText ("Add event");
        addEventButton.onClick = [this]
        {
            juce::String e;
            if (! commitEventFields())
            {
                eventResult.setText (eventFieldsError(), juce::dontSendNotification);
                return;
            }
            eventResult.setText (addEvent (eventFieldsText(), e) ? "Event added" : e,
                                 juce::dontSendNotification);
        };
        addAndMakeVisible (addEventButton);

        editEventButton.setButtonText ("Edit event");
        editEventButton.onClick = [this]
        {
            juce::String e;
            if (! commitEventFields())
            {
                eventResult.setText (eventFieldsError(), juce::dontSendNotification);
                return;
            }
            eventResult.setText (editEvent (eventBox.getSelectedItemIndex(),
                                            eventFieldsText(), e)
                                     ? "Event edited" : e,
                                 juce::dontSendNotification);
        };
        addAndMakeVisible (editEventButton);

        deleteEventButton.setButtonText ("Delete event");
        deleteEventButton.onClick = [this]
        {
            juce::String e;
            eventResult.setText (deleteEvent (eventBox.getSelectedItemIndex(), e)
                                     ? "Event deleted" : e,
                                 juce::dontSendNotification);
        };
        addAndMakeVisible (deleteEventButton);

        realiseEventsButton.setButtonText ("Realise thread -> events");
        realiseEventsButton.onClick = [this]
        {
            juce::String e;
            eventResult.setText (realiseSelectedThreadToEvents (e)
                                     ? "Events replaced by the realisation" : e,
                                 juce::dontSendNotification);
        };
        addAndMakeVisible (realiseEventsButton);

        eventResult.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        eventResult.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (eventResult);

        // Material assignment (A/B/C).
        materialBox.addItem ("Counterpoint (A)", 1);
        materialBox.addItem ("Held (B)", 2);
        materialBox.addItem ("Repeated (C)", 3);
        materialBox.setSelectedItemIndex (0, juce::dontSendNotification);
        materialBox.setTooltip ("Material\nwhich of the three textures the "
                                "assigned thread's events play");
        addAndMakeVisible (materialBox);

        assignButton.setButtonText ("Assign material");
        assignButton.onClick = [this]
        {
            const int kind = materialBox.getSelectedItemIndex();
            if (kind == (int) guerrero::MaterialType::RepeatedNotes && ! repeatField.commit())
            {
                materialResult.setText (repeatField.getValidationError(), juce::dontSendNotification);
                return;
            }
            if (! setMaterialAssignment (threadBox.getSelectedItemIndex(), kind, repeatCount()))
            {
                materialResult.setText ("Assign: no thread selected", juce::dontSendNotification);
                return;
            }
            materialResult.setText (materialAssignmentText(), juce::dontSendNotification);
        };
        addAndMakeVisible (assignButton);

        materialResult.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        materialResult.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (materialResult);

        // Masses (M3) - structured window, scales and thread references.
        massBox.setTextWhenNothingSelected ("No mass selected");
        massBox.setTooltip ("Mass\nwhich mass the window and scales below edit");
        massBox.onChange = [this] { loadMassForm (massBox.getSelectedItemIndex()); };
        addAndMakeVisible (massBox);

        massStartField.setValue (0.0, false);
        massStartField.setCaptionWidth (44);
        massDurationField.setValue (4.0, false);
        massDurationField.setCaptionWidth (56);
        massDurationField.setRange (1.0, 1000000.0);
        massTimeScaleField.setValue (1.0, false);
        massTimeScaleField.setCaptionWidth (70);
        massPitchScaleField.setValue (1.0, false);
        massPitchScaleField.setCaptionWidth (74);
        for (auto* field : { &massStartField, &massDurationField,
                             &massTimeScaleField, &massPitchScaleField })
            addAndMakeVisible (*field);

        massThreadsField.setValidator ([] (const juce::String& text)
        {
            if (text.isEmpty() || ! text.containsOnly ("0123456789"))
                return juce::String ("a mass reference is not a valid thread id");
            return text.getLargeIntValue() == 0
                       ? juce::String ("a mass reference is not a valid thread id")
                       : juce::String();
        });
        massThreadsField.setAllowDuplicates (true);
        massThreadsField.setItems ({ "3" });
        massThreadsField.setTooltip ("Thread ids referenced by the mass (duplicates preserved)");
        addAndMakeVisible (massThreadsField);

        applyMassButton.setButtonText ("Apply mass");
        applyMassButton.onClick = [this]
        {
            juce::String error;
            if (! commitMassFields())
            {
                massResult.setText (massFieldsError(), juce::dontSendNotification);
                return;
            }
            if (! applyMass (massBox.getSelectedItemIndex(), massFieldsText(), error))
            {
                massResult.setText (error, juce::dontSendNotification);
                return;
            }
            massResult.setText (previewMass (massBox.getSelectedItemIndex()),
                                juce::dontSendNotification);
        };
        addAndMakeVisible (applyMassButton);

        massResult.setMultiLine (true);
        massResult.setReadOnly (true);
        massResult.setFont (juce::Font (juce::FontOptions (14.0f).withName (
            juce::Font::getDefaultMonospacedFontName())));
        addAndMakeVisible (massResult);

        // Form, textures and provenance (M4) - structured controls.
        sectionBox.setTextWhenNothingSelected ("No section selected");
        sectionBox.setTooltip ("Section\nwhich section's form, textures and "
                               "provenance are shown below");
        sectionBox.onChange = [this] { loadSectionForm (sectionBox.getSelectedItemIndex()); };
        addAndMakeVisible (sectionBox);

        formTotalField.setValue (188.0, false);
        formTotalField.setCaptionWidth (48);
        formTotalField.setTooltip ("Total measures of the piece");
        addAndMakeVisible (formTotalField);

        formWeightsField.setValidator ([] (const juce::String& text)
        {
            const auto utf8 = text.toRawUTF8();
            char* end = nullptr;
            const double value = std::strtod (utf8, &end);
            if (text.isEmpty() || end == utf8 || *end != 0 || ! std::isfinite (value))
                return juce::String ("a weight is not a number");
            if (value < 0.0)
                return juce::String ("a weight must be non-negative");
            return juce::String();
        });
        formWeightsField.setAllowDuplicates (true);
        formWeightsField.setItems ({ "93", "60", "21", "14" });
        formWeightsField.setTooltip ("Section weights passed to the formal plan (transient)");
        addAndMakeVisible (formWeightsField);

        planButton.setButtonText ("Plan");
        planButton.onClick = [this]
        {
            if (! formTotalField.commit())
            {
                planResult.setText (formTotalField.getValidationError(),
                                    juce::dontSendNotification);
                return;
            }
            planResult.setText (planSections ((int) std::llround (formTotalField.getValue()),
                                              weightsText()),
                                juce::dontSendNotification);
        };
        addAndMakeVisible (planButton);

        planResult.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        planResult.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (planResult);

        sectionNameField.setText ("I", false);
        sectionNameField.setCaptionWidth (48);
        sectionNameField.setTooltip ("Section name");
        addAndMakeVisible (sectionNameField);

        sectionStartField.setValue (0.0, false);
        sectionStartField.setCaptionWidth (42);
        sectionDurationField.setValue (8.0, false);
        sectionDurationField.setCaptionWidth (56);
        sectionDurationField.setRange (1.0, 1000000.0);
        addAndMakeVisible (sectionStartField);
        addAndMakeVisible (sectionDurationField);

        sectionMassesField.setValidator ([] (const juce::String& text)
        {
            if (text.isEmpty() || ! text.containsOnly ("0123456789")
                || text.getLargeIntValue() == 0)
                return juce::String ("a section reference is not a valid mass id");
            return juce::String();
        });
        sectionMassesField.setAllowDuplicates (true);
        sectionMassesField.setItems ({ "10" });
        sectionMassesField.setTooltip ("Mass ids referenced by the section (duplicates preserved)");
        addAndMakeVisible (sectionMassesField);

        applySectionButton.setButtonText ("Apply section");
        applySectionButton.onClick = [this]
        {
            juce::String error;
            if (! commitSectionFields())
            {
                sectionResult.setText (sectionFieldsError(), juce::dontSendNotification);
                return;
            }
            if (! applySection (sectionBox.getSelectedItemIndex(),
                                sectionFieldsText(), error))
            {
                sectionResult.setText (error, juce::dontSendNotification);
                return;
            }
            sectionResult.setText ("Section applied", juce::dontSendNotification);
        };
        addAndMakeVisible (applySectionButton);

        sectionResult.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        sectionResult.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (sectionResult);

        scheduleTable.setColumns ({
            compositionlab::ui::LabTableColumn::choice ("Texture",
                { "alpha", "beta", "gamma" }, 1.2f, 76),
            compositionlab::ui::LabTableColumn::number ("Measures", 0.8f, 52, false, "4"),
            compositionlab::ui::LabTableColumn::number ("Group mask", 0.8f, 58, false, "1"),
            compositionlab::ui::LabTableColumn::text ("Placements", 2.0f, 110, true)
        });
        scheduleTable.setColumnValidator (3, [] (const juce::String& cell)
        {
            juce::StringArray tokens;
            tokens.addTokens (cell, " ,\t", "");
            tokens.removeEmptyStrings();
            for (const auto& token : tokens)
            {
                const int colon = token.indexOfChar (':');
                if (colon <= 0 || colon >= token.length() - 1)
                    return juce::String ("a placement must be mass:group");
                const auto massPart = token.substring (0, colon);
                const auto groupPart = token.substring (colon + 1);
                if (! massPart.containsOnly ("0123456789")
                    || ! groupPart.containsOnly ("0123456789"))
                    return juce::String ("a placement must be mass:group");
            }
            return juce::String();
        });
        scheduleTable.setTooltip (
            "Texture segments: texture, measures, group mask and mass:group placements");
        scheduleTable.setText (oleadaScheduleText());
        addAndMakeVisible (scheduleTable);

        presetButton.setButtonText ("Oleada preset");
        presetButton.onClick = [this]
        {
            scheduleTable.setText (oleadaScheduleText());
            scheduleResult.setText ({}, juce::dontSendNotification);
        };
        addAndMakeVisible (presetButton);

        validateScheduleButton.setButtonText ("Validate schedule");
        validateScheduleButton.onClick = [this]
        {
            juce::String error;
            if (! scheduleTable.validate (error))
            {
                scheduleResult.setText ("Schedule: " + error, juce::dontSendNotification);
                return;
            }
            if (! formTotalField.commit())
            {
                scheduleResult.setText ("Schedule: " + formTotalField.getValidationError(),
                                        juce::dontSendNotification);
                return;
            }
            scheduleResult.setText (validateSchedule (
                                        scheduleTable.getText(),
                                        (int) std::llround (formTotalField.getValue())),
                                    juce::dontSendNotification);
        };
        addAndMakeVisible (validateScheduleButton);

        scheduleResult.setFont (upic::type_theme::font (upic::type_theme::look().warningCaption));
        scheduleResult.setColour (juce::Label::textColourId, juce::Colour (wb::look().body));
        addAndMakeVisible (scheduleResult);

        provenanceView.setMultiLine (true);
        provenanceView.setReadOnly (true);
        provenanceView.setFont (juce::Font (juce::FontOptions (13.0f).withName (
            juce::Font::getDefaultMonospacedFontName())));
        addAndMakeVisible (provenanceView);

        exportProvenanceButton.setButtonText ("Show provenance");
        exportProvenanceButton.onClick = [this]
        {
            juce::String error;
            if (! scheduleTable.validate (error))
            {
                provenanceView.setText ("Provenance: " + error,
                                        juce::dontSendNotification);
                return;
            }
            provenanceView.setText (provenanceText (scheduleTable.getText()),
                                    juce::dontSendNotification);
        };
        addAndMakeVisible (exportProvenanceButton);

        // The action bar (M5).
        actionThreads.setButtonText ("Project threads");
        actionThreads.onClick = [this] { triggerAction (0); };
        addAndMakeVisible (actionThreads);

        actionForm.setButtonText ("Project form");
        actionForm.onClick = [this] { triggerAction (1); };
        addAndMakeVisible (actionForm);

        actionEvents.setButtonText ("Project events");
        actionEvents.onClick = [this] { triggerAction (2); };
        addAndMakeVisible (actionEvents);

        actionRebake.setButtonText ("Re-bake");
        actionRebake.onClick = [this] { triggerAction (3); };
        addAndMakeVisible (actionRebake);

        actionExport.setButtonText ("Export...");
        actionExport.onClick = [this] { triggerAction (4); };
        addAndMakeVisible (actionExport);

        // The document row (M6). These are the Guerrero commands that used to
        // sit in the app's File menu; the workbench is where the document is,
        // so they live beside the projections it drives.
        actionLoad.setButtonText ("Load...");
        actionLoad.onClick = [this] { triggerAction (5); };
        addAndMakeVisible (actionLoad);

        actionSave.setButtonText ("Save...");
        actionSave.onClick = [this] { triggerAction (6); };
        addAndMakeVisible (actionSave);

        actionUndo.setButtonText ("Undo");
        actionUndo.onClick = [this] { triggerAction (7); };
        addAndMakeVisible (actionUndo);

        actionRedo.setButtonText ("Redo");
        actionRedo.onClick = [this] { triggerAction (8); };
        addAndMakeVisible (actionRedo);

        actionFreeze.setButtonText ("Freeze");
        actionFreeze.onClick = [this] { triggerAction (9); };
        addAndMakeVisible (actionFreeze);

        actionImportStation.setButtonText ("Import station...");
        actionImportStation.setTooltip ("Import notes from a saved 3D Station file");
        actionImportStation.onClick = [this] { triggerAction (11); };
        addAndMakeVisible (actionImportStation);
        actionAdopt.setButtonText ("Adopt arcs");
        actionAdopt.onClick = [this] { triggerAction (10); };
        addAndMakeVisible (actionAdopt);

        // P7: the two action rows are rows of actions. They wear one type
        // step - the interactive one, because neither of them holds a
        // primary action - and they can be read back as a row.
        upic::buttonIcons::declareActionRow ({ &actionLoad, &actionSave, &actionImportStation, &actionUndo,
                                               &actionRedo, &actionFreeze, &actionAdopt });
        upic::buttonIcons::declareActionRow ({ &actionThreads, &actionForm, &actionEvents,
                                               &actionRebake, &actionExport });

        updateActionStates();

        setWantsKeyboardFocus (true);
        setTab (0);
    }

    void GuerreroWorkbench::setDocument (GuerreroDocument* newDocument)
    {
        document = newDocument;
        refreshFromDocument();
    }

    bool GuerreroWorkbench::applyMeters (const juce::String& text,
                                         juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }

        std::vector<guerrero::MeterEntry> meters;
        for (const auto& line : juce::StringArray::fromLines (text))
        {
            juce::StringArray tokens;
            tokens.addTokens (line, " ,\t", "");
            tokens.removeEmptyStrings();
            if (tokens.isEmpty())
                continue;
            if (tokens.size() != 3)
            {
                error = "a meter line is measure numerator denominator";
                return false;
            }
            for (const auto& token : tokens)
                if (! token.containsOnly ("0123456789"))
                {
                    error = "a meter field is not a number";
                    return false;
                }
            const int measure = tokens[0].getIntValue() - 1;
            const int numerator = tokens[1].getIntValue();
            const int denominator = tokens[2].getIntValue();
            if (measure < 0 || numerator < 1 || numerator > 64
                || denominator < 1 || denominator > 64
                || (denominator & (denominator - 1)) != 0)
            {
                error = "a meter is outside 1..64 or its denominator is not a power of two";
                return false;
            }
            if (! meters.empty() && measure <= (int) meters.back().measure)
            {
                error = "meters must be in increasing measure order";
                return false;
            }
            meters.push_back ({ (std::uint32_t) measure,
                                (std::uint32_t) numerator,
                                (std::uint32_t) denominator });
        }

        std::string failure;
        if (! document->editComposition (
                [meters] (guerrero::Composition& c, std::string& why)
                {
                    (void) why;
                    c.meters = meters;
                    return true;
                }, failure))
        {
            error = juce::String (failure);
            return false;
        }
        return true;
    }

    bool GuerreroWorkbench::applyPhrases (const juce::String& text,
                                          juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }

        std::vector<guerrero::Phrase> phrases;
        for (const auto& line : juce::StringArray::fromLines (text))
        {
            juce::StringArray tokens;
            tokens.addTokens (line, " ,\t", "");
            tokens.removeEmptyStrings();
            if (tokens.isEmpty())
                continue;
            if (tokens.size() < 4)
            {
                error = "a phrase line is id kind start end [name]";
                return false;
            }
            for (const int i : { 0, 2, 3 })
                if (! tokens[i].containsOnly ("0123456789"))
                {
                    error = "a phrase id or measure is not a number";
                    return false;
                }
            const int id = tokens[0].getIntValue();
            const auto kind = tokens[1].toLowerCase();
            const int start = tokens[2].getIntValue();
            const int end = tokens[3].getIntValue();
            if (id < 1 || start < 1 || end < start)
            {
                error = "a phrase needs id >= 1 and end >= start";
                return false;
            }
            if (kind != "architectural" && kind != "articulation")
            {
                error = "a phrase kind is architectural or articulation";
                return false;
            }
            juce::String name;
            for (int i = 4; i < tokens.size(); ++i)
                name << (i > 4 ? " " : "") << tokens[i];

            for (const auto& existing : phrases)
                if ((int) existing.id == id)
                {
                    error = "a phrase id is repeated";
                    return false;
                }
            guerrero::Phrase phrase;
            phrase.id = (std::uint32_t) id;
            phrase.kind = kind == "architectural"
                              ? guerrero::PhraseKind::Architectural
                              : guerrero::PhraseKind::Articulation;
            phrase.name = name.toStdString();
            phrase.startMeasure = (std::uint32_t) (start - 1);
            phrase.endMeasure = (std::uint32_t) end;
            phrases.push_back (std::move (phrase));
        }

        std::string failure;
        if (! document->editComposition (
                [phrases] (guerrero::Composition& c, std::string& why)
                {
                    (void) why;
                    c.phrases = phrases;
                    return true;
                }, failure))
        {
            error = juce::String (failure);
            return false;
        }
        return true;
    }

    bool GuerreroWorkbench::applyGrids (const juce::String& text,
                                        juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }

        struct Group
        {
            std::uint32_t voice = 1;
            std::vector<guerrero::RhythmGrid::MeasureGrid> measures;
        };
        std::map<std::uint32_t, Group> groups;

        for (const auto& line : juce::StringArray::fromLines (text))
        {
            juce::StringArray tokens;
            tokens.addTokens (line, " ,\t", "");
            tokens.removeEmptyStrings();
            if (tokens.isEmpty())
                continue;
            if (tokens.size() < 3)
            {
                error = "a grid line is voice measure subdivisions...";
                return false;
            }
            for (const auto& token : tokens)
                if (! token.containsOnly ("0123456789"))
                {
                    error = "a grid field is not a number";
                    return false;
                }
            const int voice = tokens[0].getIntValue();
            const int measure = tokens[1].getIntValue() - 1;
            if (voice < 1 || voice > 128 || measure < 0)
            {
                error = "a grid needs voice 1..128 and a 1-based measure";
                return false;
            }
            auto& group = groups[(std::uint32_t) voice];
            group.voice = (std::uint32_t) voice;
            if ((int) group.measures.size() != measure)
            {
                error = "grid measures for a voice must be contiguous from 1";
                return false;
            }
            const auto meter = document->composition().meterForMeasure (
                (std::uint32_t) measure);
            if (tokens.size() - 2 != (int) meter.numerator)
            {
                error = "a grid line needs one subdivision per beat of its meter";
                return false;
            }
            std::vector<std::uint32_t> subdivisions;
            for (int i = 2; i < tokens.size(); ++i)
            {
                const int value = tokens[i].getIntValue();
                if (value < 4 || value > 32)
                {
                    error = "a grid subdivision is outside 4..32";
                    return false;
                }
                subdivisions.push_back ((std::uint32_t) value);
            }
            group.measures.push_back ({ (std::uint32_t) measure,
                                        std::move (subdivisions) });
        }

        std::vector<guerrero::RhythmGrid> grids;
        for (auto& entry : groups)
        {
            guerrero::RhythmGrid grid;
            grid.voiceId = (guerrero::VoiceId) entry.second.voice;
            grid.measures = std::move (entry.second.measures);
            grids.push_back (std::move (grid));
        }

        std::string failure;
        if (! document->editComposition (
                [grids] (guerrero::Composition& c, std::string& why)
                {
                    (void) why;
                    c.rhythmGrids = grids;
                    return true;
                }, failure))
        {
            error = juce::String (failure);
            return false;
        }
        return true;
    }

    bool GuerreroWorkbench::applySegments (const juce::String& text,
                                           juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }

        auto beat = [] (double value)
        {
            return guerrero::RationalBeatTime (
                       (std::int64_t) std::llround (value * 1.0e6), 1000000)
                .canonical();
        };

        const auto& existingSegments = document->composition().segmentations;
        std::vector<guerrero::Segmentation> segments;
        for (const auto& line : juce::StringArray::fromLines (text))
        {
            juce::StringArray tokens;
            tokens.addTokens (line, " ,\t", "");
            tokens.removeEmptyStrings();
            if (tokens.isEmpty())
                continue;
            const auto encapsulation = std::find_if (
                existingSegments.begin(), existingSegments.end(), [&tokens] (const auto& segment)
                { return segment.encapsulationSource && tokens[0] == juce::String (segment.id); });
            if (encapsulation != existingSegments.end())
            {
                if (line.trim() != formatSegment (*encapsulation)
                    || std::any_of (segments.begin(), segments.end(), [&encapsulation] (const auto& segment)
                                    { return segment.id == encapsulation->id; }))
                {
                    error = "Use the Composition Lab to remove or replace an encapsulation.";
                    return false;
                }
                segments.push_back (*encapsulation);
                continue;
            }
            if (tokens.size() < 8)
            {
                error = "a segment line is id name relationship slots srcStart srcDur dstStart dstDur [voices]";
                return false;
            }
            if (! tokens[0].containsOnly ("0123456789"))
            {
                error = "a segment id is not a number";
                return false;
            }
            const int id = tokens[0].getIntValue();
            const auto relationship = tokens[2].toLowerCase();
            if (id < 1
                || (relationship != "proportional" && relationship != "equalmesh"))
            {
                error = "a segment needs id >= 1 and proportional/equalmesh";
                return false;
            }
            if (! tokens[3].containsOnly ("0123456789"))
            {
                error = "the segment slots are not a number";
                return false;
            }
            const int slots = tokens[3].getIntValue();
            if (slots < 1 || slots > 32)
            {
                error = "the segment slots must be 1..32";
                return false;
            }
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            for (int i = 0; i < 4; ++i)
            {
                if (! tokens[4 + i].containsOnly ("0123456789+-.eE"))
                {
                    error = "a segment beat is not a number";
                    return false;
                }
                values[i] = tokens[4 + i].getDoubleValue();
            }
            if (! std::isfinite (values[0]) || values[0] < 0.0
                || ! std::isfinite (values[1]) || ! (values[1] > 0.0)
                || ! std::isfinite (values[2]) || values[2] < 0.0
                || ! std::isfinite (values[3]) || ! (values[3] > 0.0))
            {
                error = "segment starts must be >= 0 and durations positive";
                return false;
            }

            guerrero::Segmentation segment;
            segment.id = (std::uint32_t) id;
            segment.name = tokens[1].toStdString();
            segment.relationship =
                relationship == "equalmesh"
                    ? guerrero::SegmentationRelationship::EqualMesh
                    : guerrero::SegmentationRelationship::Proportional;
            segment.slotCount = (std::uint32_t) slots;
            segment.sourceStart = beat (values[0]);
            segment.sourceDuration = beat (values[1]);
            segment.destinationStart = beat (values[2]);
            segment.destinationDuration = beat (values[3]);
            for (int i = 8; i < tokens.size(); ++i)
            {
                if (! tokens[i].containsOnly ("0123456789"))
                {
                    error = "a segment voice is not a number";
                    return false;
                }
                const int voice = tokens[i].getIntValue();
                if (voice < 1 || voice > 128)
                {
                    error = "a segment voice is outside 1..128";
                    return false;
                }
                segment.sourceVoices.push_back ((guerrero::VoiceId) voice);
            }
            for (const auto& existing : segments)
            {
                if (existing.id == segment.id)
                {
                    error = "a segment id is repeated";
                    return false;
                }
            }
            segments.push_back (std::move (segment));
        }

        for (const auto& existing : existingSegments)
            if (existing.encapsulationSource
                && std::none_of (segments.begin(), segments.end(), [&existing] (const auto& segment)
                                 { return segment.id == existing.id; }))
            {
                error = "Use the Composition Lab to remove or replace an encapsulation.";
                return false;
            }

        std::string failure;
        if (! document->editComposition (
                [segments] (guerrero::Composition& c, std::string& why) mutable
                {
                    (void) why;
                    // An unchanged segment definition keeps its poured-event
                    // ownership; a redefined one starts without it.
                    for (auto& segment : segments)
                    {
                        if (segment.encapsulationSource)
                            continue;
                        const auto it = std::find_if (
                            c.segmentations.begin(), c.segmentations.end(),
                            [&segment] (const guerrero::Segmentation& old)
                            { return old.id == segment.id; });
                        if (it == c.segmentations.end())
                            continue;
                        if (it->sourceStart == segment.sourceStart
                            && it->sourceDuration == segment.sourceDuration
                            && it->destinationStart == segment.destinationStart
                            && it->destinationDuration == segment.destinationDuration
                            && it->slotCount == segment.slotCount
                            && it->relationship == segment.relationship
                            && it->sourceVoices == segment.sourceVoices)
                            segment.pouredEventIds = it->pouredEventIds;
                    }
                    c.segmentations = segments;
                    return true;
                }, failure))
        {
            error = juce::String (failure);
            return false;
        }
        return true;
    }

    bool GuerreroWorkbench::clearSecondLayer (juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        std::string failure;
        if (! document->editComposition (
                [] (guerrero::Composition& c, std::string& why)
                {
                    (void) why;
                    c.secondLayer.clear();
                    for (auto& segment : c.segmentations)
                        segment.pouredEventIds.clear();
                    return true;
                }, failure))
        {
            error = juce::String (failure);
            return false;
        }
        return true;
    }

    bool GuerreroWorkbench::clearReductions (juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        std::string failure;
        if (! document->editComposition (
                [] (guerrero::Composition& c, std::string& why)
                {
                    (void) why;
                    c.reductions.clear();
                    return true;
                }, failure))
        {
            error = juce::String (failure);
            return false;
        }
        return true;
    }

    juce::String GuerreroWorkbench::layersSummary (const guerrero::Composition& c)
    {
        juce::String s;
        auto line = [&s] (const juce::String& text) { s << text << "\n"; };

        line ("Chords");
        int chordEvents = 0;
        for (const auto& e : c.events)
        {
            if (e.chord.empty())
                continue;
            ++chordEvents;
            s << "  event " << (juce::int64) e.id << ": "
              << (int) (e.pitch.has_value() ? e.pitch->value : 0);
            for (const auto& p : e.chord)
                s << " + " << (int) p.value;
            s << "\n";
        }
        if (chordEvents == 0)
            line ("  (none)");

        line ("Second layer: " + juce::String ((int) c.secondLayer.size())
              + " events");

        line ("Meters");
        if (c.meters.empty())
            line ("  (default 4/4)");
        else
            for (const auto& m : c.meters)
                line ("  m" + juce::String ((int) m.measure + 1) + " "
                      + juce::String ((int) m.numerator) + "/"
                      + juce::String ((int) m.denominator));

        line ("Phrases");
        if (c.phrases.empty())
            line ("  (none)");
        else
            for (const auto& p : c.phrases)
                line ("  " + juce::String (p.kind == guerrero::PhraseKind::Architectural
                                                ? "architectural" : "articulation")
                      + " " + juce::String (p.name) + " ["
                      + juce::String ((int) p.startMeasure) + ".."
                      + juce::String ((int) p.endMeasure) + "]");

        line ("Rhythm grids");
        if (c.rhythmGrids.empty())
            line ("  (none)");
        else
            for (const auto& g : c.rhythmGrids)
            {
                juce::String row = "  voice " + juce::String ((int) g.voiceId);
                for (const auto& m : g.measures)
                {
                    row << " | m" << (int) m.measure << ":";
                    for (const auto sub : m.subdivisions)
                        row << " " << (int) sub;
                }
                line (row);
            }

        line ("Segments");
        if (c.segmentations.empty())
            line ("  (none)");
        else
            for (const auto& seg : c.segmentations)
            {
                juce::String row = "  " + juce::String ((int) seg.id) + " "
                    + juce::String (seg.name) + " ("
                    + (seg.relationship == guerrero::SegmentationRelationship::EqualMesh
                           ? "equal mesh" : "proportional")
                    + ", " + juce::String ((int) seg.slotCount) + " slots) "
                    + juce::String (seg.sourceStart.toDouble(), 2) + "..+"
                    + juce::String (seg.sourceDuration.toDouble(), 2) + " -> "
                    + juce::String (seg.destinationStart.toDouble(), 2) + "..+"
                    + juce::String (guerrero::resolvedDestinationDuration (seg)
                                        .toDouble(), 2);
                if (! seg.sourceVoices.empty())
                {
                    row << " voices";
                    for (const auto v : seg.sourceVoices)
                        row << " " << (int) v;
                }
                line (row);
            }

        line ("Reductions");
        if (c.reductions.empty())
            line ("  (none)");
        else
            for (const auto& r : c.reductions)
            {
                juce::String kind;
                switch (r.kind)
                {
                    case guerrero::ReductionKind::VoiceCondensation:
                        kind = "voice-condensation"; break;
                    case guerrero::ReductionKind::TimeCompression:
                        kind = "time-compression"; break;
                    case guerrero::ReductionKind::Basins:
                        kind = "basins"; break;
                    case guerrero::ReductionKind::Migration:
                        kind = "migration"; break;
                }
                juce::String row = "  " + juce::String ((int) r.id) + " "
                      + juce::String (r.name)
                      + " (" + kind + ") "
                      + juce::String ((int) r.sourceEvents) + "->"
                      + juce::String ((int) r.resultEvents) + " events, "
                      + juce::String ((int) r.targetVoices) + " target voices";
                if (r.selectionStart.has_value()
                    && r.selectionEnd.has_value())
                    row << " selection "
                        << juce::String (r.selectionStart->toDouble(), 2)
                        << ".." << juce::String (r.selectionEnd->toDouble(), 2);
                line (row);
            }

        if (! c.generatorPassages.empty())
        {
            line ("Generated passages");
            for (const auto& passage : c.generatorPassages)
                line ("  " + juce::String (passage.recipe.generatorId)
                      + " v" + juce::String (passage.recipe.generatorVersion)
                      + ", seed " + juce::String (std::to_string (passage.recipe.seed))
                      + ", " + juce::String (passage.eventCount) + " events, beats "
                      + juce::String (passage.startBeat.toDouble(), 3) + " to "
                      + juce::String (passage.endBeat.toDouble(), 3));
        }

        if (! c.stationImports.empty())
        {
            line ("Station imports");
            for (const auto& imported : c.stationImports)
                line ("  " + juce::String (imported.sourceFile) + " ("
                      + juce::String ((int) imported.eventSources.size()) + " events)");
        }

        line ("Modulations");
        if (c.modulations.empty())
            line ("  (none)");
        else
            for (const auto& m : c.modulations)
            {
                juce::String row = "  " + juce::String ((int) m.id) + " "
                                   + juce::String (m.name) + " ("
                                   + juce::String (m.operation) + ") "
                                   + juce::String ((int) m.sourceEvents) + "->"
                                   + juce::String ((int) m.resultEvents)
                                   + " events, "
                                   + juce::String ((int) m.changedEvents)
                                   + " changed";
                if (! m.palette.empty())
                {
                    row << " palette";
                    for (const auto material : m.palette)
                        row << " " << juce::String ((int) material);
                }
                if (m.seed != 0)
                    row << " seed " << juce::String (std::to_string (m.seed));
                if (m.resampleSteps > 0)
                    row << " steps " << juce::String ((int) m.resampleSteps);
                if (! m.splineKind.empty())
                    row << " " << juce::String (m.splineKind);
                if (! upic::exactlyEqual (m.tension, 0.0))
                    row << " tension " << juce::String (m.tension, 2);
                line (row);
            }

        return s;
    }

    void GuerreroWorkbench::refreshFromDocument()
    {
        updateActionStates();

        const auto previousThread = threadBox.getText();
        curveBox.clear (juce::dontSendNotification);
        threadBox.clear (juce::dontSendNotification);
#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
        const int previousVoiceId = gendynVoice.getSelectedId();
        gendynVoice.clear (juce::dontSendNotification);
        assignGendyn.setEnabled (false);
        clearGendyn.setEnabled (false);
#endif
        voiceBox.clear (juce::dontSendNotification);
        seedBox.clear (juce::dontSendNotification);
        massBox.clear (juce::dontSendNotification);
        sectionBox.clear (juce::dontSendNotification);
        eventBox.clear (juce::dontSendNotification);

        eventFormError.clear();
        massFormError.clear();
        sectionFormError.clear();
        transformFormError.clear();
        rhythmFieldsError.clear();

        if (document == nullptr || ! document->hasDocument())
        {
            layersText.setText ("No document.", juce::dontSendNotification);
            metersTable.setLines ({});
            phrasesTable.setLines ({});
            gridsTable.setLines ({});
            segmentsTable.setLines ({});
            knotsTable.setLines ({});
            loadMaterialAssignment();
            resized();
            return;
        }

        const auto& c = document->composition();
#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
        std::set<int> playbackIds;
        for (const auto& event : c.events)
            if (event.voiceId > 0 && event.voiceId <= (unsigned) std::numeric_limits<int>::max())
                playbackIds.insert ((int) event.voiceId);
        for (const auto& event : c.secondLayer)
            if (event.voiceId > 0 && event.voiceId <= (unsigned) std::numeric_limits<int>::max())
                playbackIds.insert ((int) event.voiceId);
        for (int id : playbackIds) gendynVoice.addItem ("Voice " + juce::String (id), id);
        if (! playbackIds.empty())
            gendynVoice.setSelectedId (playbackIds.count (previousVoiceId) ? previousVoiceId : *playbackIds.begin(),
                                       juce::dontSendNotification);
        assignGendyn.setEnabled (! playbackIds.empty());
        clearGendyn.setEnabled (! playbackIds.empty());
#endif
        layersText.setText (layersSummary (c), juce::dontSendNotification);
        metersTable.setLines (formatMeters (c));
        phrasesTable.setLines (formatPhrases (c));
        gridsTable.setLines (formatGrids (c));
        segmentsTable.setLines (formatSegments (c));

        int index = 0;
        for (const auto& e : c.envelopes)
            curveBox.addItem ("Envelope " + juce::String (e.id), ++index);
        for (const auto& s : c.seeds)
            curveBox.addItem ("Seed " + juce::String (s.id), ++index);
        for (const auto& t : c.threads)
            curveBox.addItem ("Thread " + juce::String (t.id), ++index);

        for (size_t i = 0; i < c.threads.size(); ++i)
            threadBox.addItem ("Thread " + juce::String (c.threads[i].id), (int) i + 1);
        for (size_t i = 0; i < c.threads.size(); ++i)
            voiceBox.addItem ("Thread " + juce::String (c.threads[i].id), (int) i + 1);
        for (size_t i = 0; i < c.masses.size(); ++i)
            massBox.addItem ("Mass " + juce::String (c.masses[i].id), (int) i + 1);
        for (size_t i = 0; i < c.sections.size(); ++i)
            sectionBox.addItem ("Section " + juce::String (c.sections[i].id)
                                    + " " + juce::String (c.sections[i].name), (int) i + 1);
        for (size_t i = 0; i < c.seeds.size(); ++i)
            seedBox.addItem ("Seed " + juce::String (c.seeds[i].id), (int) i + 1);

        for (size_t i = 0; i < c.events.size(); ++i)
            eventBox.addItem ("Event " + juce::String ((juce::int64) c.events[i].id)
                                  + " @" + juce::String (c.events[i].startTime.toDouble(), 3),
                              (int) i + 1);

        if (curveBox.getNumItems() > 0)
        {
            curveBox.setSelectedItemIndex (0, juce::dontSendNotification);
            loadKnotsForCurve (0);
        }
        else
        {
            knotsTable.setLines ({});
        }
        if (threadBox.getNumItems() > 0)
        {
            int selected = 0;
            for (int i = 0; i < threadBox.getNumItems(); ++i)
                if (threadBox.getItemText (i) == previousThread)
                {
                    selected = i;
                    break;
                }
            threadBox.setSelectedItemIndex (selected, juce::dontSendNotification);
        }
        loadMaterialAssignment();
        if (voiceBox.getNumItems() > 0)
            voiceBox.setSelectedItemIndex (0, juce::dontSendNotification);
        if (sectionBox.getNumItems() > 0)
        {
            sectionBox.setSelectedItemIndex (0, juce::dontSendNotification);
            loadSectionForm (0);
        }
        if (seedBox.getNumItems() > 0)
            seedBox.setSelectedItemIndex (0, juce::dontSendNotification);
        if (eventBox.getNumItems() > 0)
        {
            eventBox.setSelectedItemIndex (0, juce::dontSendNotification);
            loadEventForm (0);
        }
        if (massBox.getNumItems() > 0)
        {
            massBox.setSelectedItemIndex (0, juce::dontSendNotification);
            loadMassForm (0);
        }

        resized();
    }

    void GuerreroWorkbench::loadKnotsForCurve (int curveIndex)
    {
        knotsTable.clearError();
        if (document == nullptr || ! document->hasDocument())
        {
            knotsTable.setLines ({});
            return;
        }

        const auto& c = document->composition();
        auto setKnots = [this] (const std::vector<guerrero::CurveKnot>& knots)
        {
            juce::String text;
            for (const auto& k : knots)
            {
                text << formatDecimal (k.time) << " "
                     << formatDecimal (k.log2Hz) << " "
                     << formatDecimal (k.amplitude);
                if (k.flags != 0)
                    text << " " << juce::String ((juce::int64) k.flags);
                text << "\n";
            }
            knotsTable.setLines (text);
        };

        int index = 0;
        for (const auto& e : c.envelopes)
        {
            if (index == curveIndex) { setKnots (e.knots); return; }
            ++index;
        }
        for (const auto& s : c.seeds)
        {
            if (index == curveIndex) { setKnots (s.knots); return; }
            ++index;
        }
        for (const auto& t : c.threads)
        {
            if (index == curveIndex) { setKnots (t.knots); return; }
            ++index;
        }
        knotsTable.setLines ({});
    }

    bool GuerreroWorkbench::applyKnotsFromTable (juce::String& error)
    {
        error.clear();
        if (! knotsTable.validate (error))
        {
            knotsTable.setError (error);
            return false;
        }
        if (! applyKnots (curveBox.getSelectedItemIndex(), knotsTable.getText(), error))
        {
            knotsTable.setError (error);
            return false;
        }
        knotsTable.clearError();
        return true;
    }

    juce::String GuerreroWorkbench::gridText() const
    {
        return gridField.getItems().joinIntoString (" ");
    }

    juce::String GuerreroWorkbench::yacenteText() const
    {
        return yacenteField.getItems().joinIntoString (" ");
    }

    int GuerreroWorkbench::repeatCount() const
    {
        return (int) std::llround (repeatField.getValue());
    }

    int GuerreroWorkbench::durationPolicyIndex() const
    {
        return juce::jmax (0, durationPolicyField.getSelectedId() - 1);
    }

    int GuerreroWorkbench::durationSeedValue() const
    {
        return (int) std::llround (durationSeedField.getValue());
    }

    bool GuerreroWorkbench::commitRhythmFields()
    {
        juce::StringArray errors;
        if (! repeatField.commit())
            errors.add (repeatField.getValidationError());
        if (! durationSeedField.commit())
            errors.add (durationSeedField.getValidationError());

        const auto grid = gridField.getItems();
        if (grid.size() != 4)
        {
            errors.add ("the grid needs four subdivisions (4-32)");
        }
        else
        {
            for (const auto& item : grid)
            {
                const auto failure = validateGridToken (item);
                if (failure.isNotEmpty()) { errors.add (failure); break; }
            }
        }

        const auto yac = yacenteField.getItems();
        if (yac.isEmpty())
        {
            errors.add ("the yacente sequence is empty");
        }
        else
        {
            for (const auto& item : yac)
            {
                const auto failure = validateYacenteToken (item);
                if (failure.isNotEmpty()) { errors.add (failure); break; }
            }
        }

        rhythmFieldsError = errors.joinIntoString ("; ");
        return rhythmFieldsError.isEmpty();
    }

    juce::String GuerreroWorkbench::eventFieldsText() const
    {
        juce::String text;
        text << eventStartField.getText().trim() << " "
             << eventDurationField.getText().trim() << " ";
        if (eventPitchMode.getSelectedId() == 2)
            text << "rest ";
        else
            text << eventPitchField.getText().trim() << " ";
        text << eventDynamicsField.getText().trim() << " "
             << eventArticulationField.getText().trim() << " "
             << eventFlagsField.getText().trim();
        for (const auto& pitch : eventChordField.getItems())
            text << " " << pitch.trim();
        return text;
    }

    juce::String GuerreroWorkbench::currentEventFieldsText() const
    {
        return eventFieldsText();
    }

    bool GuerreroWorkbench::commitEventFields()
    {
        juce::StringArray errors;
        if (! eventStartField.commit())
            errors.add (eventStartField.getValidationError());
        if (! eventDurationField.commit())
            errors.add (eventDurationField.getValidationError());
        const bool pitched = eventPitchMode.getSelectedId() == 1;
        if (pitched && ! eventPitchField.commit())
            errors.add (eventPitchField.getValidationError());
        if (! eventDynamicsField.commit())
            errors.add (eventDynamicsField.getValidationError());
        if (! eventArticulationField.commit())
            errors.add (eventArticulationField.getValidationError());
        if (! eventFlagsField.commit())
            errors.add (eventFlagsField.getValidationError());

        for (const auto& item : eventChordField.getItems())
        {
            const auto t = item.trim();
            if (t.isEmpty())
                continue;
            const bool signedPitch = t.startsWithChar ('+') || t.startsWithChar ('-');
            const auto digits = signedPitch ? t.substring (1) : t;
            if (digits.isEmpty() || ! digits.containsOnly ("0123456789"))
            {
                errors.add ("a chord pitch is not a number");
                break;
            }
        }
        if (! pitched && ! eventChordField.getItems().isEmpty())
            errors.add ("a rest cannot carry chord pitches");

        eventFormError = errors.joinIntoString ("; ");
        return eventFormError.isEmpty();
    }

    void GuerreroWorkbench::loadEventForm (int index)
    {
        eventFormError.clear();
        if (document == nullptr || ! document->hasDocument())
            return;
        const auto& events = document->composition().events;
        if (index < 0 || index >= (int) events.size())
            return;

        const auto& e = events[(size_t) index];
        eventStartField.setValue (e.startTime.toDouble(), false);
        eventDurationField.setValue (e.duration.toDouble(), false);
        if (e.pitch.has_value())
        {
            eventPitchMode.setSelectedId (1, false);
            eventPitchField.setFieldEnabled (true);
            eventPitchField.setValue ((double) e.pitch->value, false);
        }
        else
        {
            eventPitchMode.setSelectedId (2, false);
            eventPitchField.setFieldEnabled (false);
            eventPitchField.setValue (0.0, false);
        }
        eventDynamicsField.setValue (e.dynamics, false);
        eventArticulationField.setValue ((double) e.articulation, false);
        eventFlagsField.setValue ((double) e.flags, false);
        juce::StringArray chord;
        for (const auto& p : e.chord)
            chord.add (juce::String (p.value));
        eventChordField.setItems (chord);
    }

    void GuerreroWorkbench::setEventFormForTest (int start, int duration, bool rest,
                                                int pitch, double dynamics,
                                                int articulation, int eventFlagsValue)
    {
        eventStartField.setValue ((double) start, false);
        eventDurationField.setValue ((double) duration, false);
        eventPitchMode.setSelectedId (rest ? 2 : 1, false);
        eventPitchField.setFieldEnabled (! rest);
        eventPitchField.setValue ((double) pitch, false);
        eventDynamicsField.setValue (dynamics, false);
        eventArticulationField.setValue ((double) articulation, false);
        eventFlagsField.setValue ((double) eventFlagsValue, false);
        eventChordField.setItems ({});
        eventFormError.clear();
    }

    void GuerreroWorkbench::setMassFormForTest (int start, int duration,
                                                double timeScale, double pitchScale,
                                                const juce::StringArray& threads)
    {
        massStartField.setValue ((double) start, false);
        massDurationField.setValue ((double) duration, false);
        massTimeScaleField.setValue (timeScale, false);
        massPitchScaleField.setValue (pitchScale, false);
        massThreadsField.setItems (threads);
        massFormError.clear();
    }

    void GuerreroWorkbench::setSectionFormForTest (const juce::String& name,
                                                   int start, int duration,
                                                   const juce::StringArray& masses)
    {
        sectionNameField.setText (name, false);
        sectionStartField.setValue ((double) start, false);
        sectionDurationField.setValue ((double) duration, false);
        sectionMassesField.setItems (masses);
        sectionFormError.clear();
    }

    void GuerreroWorkbench::setTransformFormForTest (int kind, double paramA,
                                                     double paramB)
    {
        transformField.setSelectedId (juce::jlimit (1, 5, kind + 1), false);
        transformParamAField.setValue (paramA, false);
        transformParamBField.setValue (paramB, false);
        refreshTransformParamState();
    }

    bool GuerreroWorkbench::transformFormForTest (int threadIndex,
                                                  juce::String& error)
    {
        error.clear();
        if (! commitTransformFields())
        {
            error = transformFieldsError();
            return false;
        }
        return applyTransform (threadIndex,
                               juce::jmax (0, transformField.getSelectedId() - 1),
                               transformParamsText(), error);
    }

    juce::String GuerreroWorkbench::massFieldsText() const
    {
        juce::String text;
        text << massStartField.getText().trim() << " "
             << massDurationField.getText().trim() << " "
             << massTimeScaleField.getText().trim() << " "
             << massPitchScaleField.getText().trim();
        for (const auto& id : massThreadsField.getItems())
            text << " " << id.trim();
        return text;
    }

    bool GuerreroWorkbench::commitMassFields()
    {
        juce::StringArray errors;
        if (! massStartField.commit())
            errors.add (massStartField.getValidationError());
        if (! massDurationField.commit())
            errors.add (massDurationField.getValidationError());
        if (! massTimeScaleField.commit())
            errors.add (massTimeScaleField.getValidationError());
        if (! massPitchScaleField.commit())
            errors.add (massPitchScaleField.getValidationError());

        const auto threads = massThreadsField.getItems();
        if (threads.isEmpty())
        {
            errors.add ("a mass needs start, duration, time scale, pitch scale and a thread id");
        }
        else
        {
            for (const auto& item : threads)
            {
                const auto t = item.trim();
                if (t.isEmpty() || ! t.containsOnly ("0123456789")
                    || t.getLargeIntValue() == 0)
                {
                    errors.add ("a mass reference is not a valid thread id");
                    break;
                }
            }
        }
        massFormError = errors.joinIntoString ("; ");
        return massFormError.isEmpty();
    }

    void GuerreroWorkbench::loadMassForm (int index)
    {
        massFormError.clear();
        if (document == nullptr || ! document->hasDocument())
            return;
        const auto& masses = document->composition().masses;
        if (index < 0 || index >= (int) masses.size())
            return;

        const auto& m = masses[(size_t) index];
        massStartField.setValue (m.startTime.toDouble(), false);
        massDurationField.setValue (m.duration.toDouble(), false);
        massTimeScaleField.setValue (m.timeScale, false);
        massPitchScaleField.setValue (m.pitchScale, false);
        juce::StringArray threads;
        for (const auto id : m.threadIds)
            threads.add (juce::String ((juce::int64) id));
        massThreadsField.setItems (threads);
    }

    juce::String GuerreroWorkbench::sectionFieldsText() const
    {
        juce::String text;
        text << sectionNameField.getText().trim() << " "
             << sectionStartField.getText().trim() << " "
             << sectionDurationField.getText().trim();
        for (const auto& id : sectionMassesField.getItems())
            text << " " << id.trim();
        return text;
    }

    bool GuerreroWorkbench::commitSectionFields()
    {
        juce::StringArray errors;
        const auto name = sectionNameField.getText().trim();
        if (name.isEmpty())
            errors.add ("a section needs a name");
        else if (name.containsAnyOf (" \t,"))
            errors.add ("a section name cannot contain whitespace or commas");
        if (! sectionStartField.commit())
            errors.add (sectionStartField.getValidationError());
        if (! sectionDurationField.commit())
            errors.add (sectionDurationField.getValidationError());

        const auto masses = sectionMassesField.getItems();
        if (masses.isEmpty())
        {
            errors.add ("a section needs a name, start, duration and a mass id");
        }
        else
        {
            for (const auto& item : masses)
            {
                const auto t = item.trim();
                if (t.isEmpty() || ! t.containsOnly ("0123456789")
                    || t.getLargeIntValue() == 0)
                {
                    errors.add ("a section reference is not a valid mass id");
                    break;
                }
            }
        }
        sectionFormError = errors.joinIntoString ("; ");
        return sectionFormError.isEmpty();
    }

    void GuerreroWorkbench::loadSectionForm (int index)
    {
        sectionFormError.clear();
        if (document == nullptr || ! document->hasDocument())
            return;
        const auto& sections = document->composition().sections;
        if (index < 0 || index >= (int) sections.size())
            return;

        const auto& s = sections[(size_t) index];
        sectionNameField.setText (juce::String (s.name), false);
        sectionStartField.setValue (s.startTime.toDouble(), false);
        sectionDurationField.setValue (s.duration.toDouble(), false);
        juce::StringArray masses;
        for (const auto id : s.massIds)
            masses.add (juce::String ((juce::int64) id));
        sectionMassesField.setItems (masses);
    }

    juce::String GuerreroWorkbench::weightsText() const
    {
        return formWeightsField.getItems().joinIntoString (" ");
    }

    juce::String GuerreroWorkbench::transformParamsText() const
    {
        const int kind = juce::jmax (0, transformField.getSelectedId() - 1);
        switch (kind)
        {
            case 0:
            case 4:
                return transformParamAField.getText().trim();
            case 1:
                return {};
            case 2:
            case 3:
                return transformParamAField.getText().trim() + " "
                       + transformParamBField.getText().trim();
            default:
                return {};
        }
    }

    bool GuerreroWorkbench::commitTransformFields()
    {
        transformFormError.clear();
        const int kind = juce::jmax (0, transformField.getSelectedId() - 1);
        if (kind == 1)
            return true;

        juce::StringArray errors;
        if (! transformParamAField.commit())
            errors.add (transformParamAField.getValidationError());
        if ((kind == 2 || kind == 3) && ! transformParamBField.commit())
            errors.add (transformParamBField.getValidationError());
        if (kind == 4 && errors.isEmpty())
        {
            const double value = transformParamAField.getValue();
            if (std::abs (value - std::round (value)) > 1.0e-9)
                errors.add ("transpose needs a whole semitone count");
        }
        transformFormError = errors.joinIntoString ("; ");
        return transformFormError.isEmpty();
    }

    void GuerreroWorkbench::refreshTransformParamState()
    {
        const int kind = juce::jmax (0, transformField.getSelectedId() - 1);
        transformFormError.clear();
        switch (kind)
        {
            case 0:
                transformParamAField.setCaption ("Center");
                transformParamAField.setTooltip ("Pitch inversion center in log2(Hz)");
                transformParamAField.setFieldEnabled (true);
                transformParamBField.setFieldEnabled (false);
                break;
            case 1:
                transformParamAField.setFieldEnabled (false);
                transformParamBField.setFieldEnabled (false);
                break;
            case 2:
                transformParamAField.setCaption ("Anchor");
                transformParamAField.setTooltip ("Compress pitch anchor in log2(Hz)");
                transformParamAField.setFieldEnabled (true);
                transformParamBField.setCaption ("Scale");
                transformParamBField.setTooltip ("Compress pitch scale factor");
                transformParamBField.setFieldEnabled (true);
                break;
            case 3:
                transformParamAField.setCaption ("Anchor");
                transformParamAField.setTooltip ("Time scale anchor in beats");
                transformParamAField.setFieldEnabled (true);
                transformParamBField.setCaption ("Scale");
                transformParamBField.setTooltip ("Time scale factor");
                transformParamBField.setFieldEnabled (true);
                break;
            case 4:
                transformParamAField.setCaption ("Semitones");
                transformParamAField.setTooltip ("Transpose by semitones");
                transformParamAField.setFieldEnabled (true);
                transformParamBField.setFieldEnabled (false);
                break;
            default:
                break;
        }
    }

    compositionlab::ui::LabTableField* GuerreroWorkbench::layerTable (int which)
    {
        switch (which)
        {
            case 0: return &metersTable;
            case 1: return &phrasesTable;
            case 2: return &gridsTable;
            case 3: return &segmentsTable;
            default: return nullptr;
        }
    }

    const compositionlab::ui::LabTableField*
    GuerreroWorkbench::layerTable (int which) const
    {
        switch (which)
        {
            case 0: return &metersTable;
            case 1: return &phrasesTable;
            case 2: return &gridsTable;
            case 3: return &segmentsTable;
            default: return nullptr;
        }
    }

    int GuerreroWorkbench::layerTableRowCountForTest (int which) const
    {
        const auto* table = layerTable (which);
        return table != nullptr ? table->getRowCount() : 0;
    }

    int GuerreroWorkbench::layerTableColumnCountForTest (int which) const
    {
        const auto* table = layerTable (which);
        return table != nullptr ? table->getColumnCount() : 0;
    }

    juce::String GuerreroWorkbench::layerTableTextForTest (int which) const
    {
        const auto* table = layerTable (which);
        return table != nullptr ? table->getText() : juce::String();
    }

    bool GuerreroWorkbench::layerTableSetCellForTest (int which, int row, int col,
                                                      const juce::String& text)
    {
        auto* table = layerTable (which);
        return table != nullptr && table->setCellText (row, col, text);
    }

    juce::String GuerreroWorkbench::layerTableValidationForTest (int which) const
    {
        const auto* table = layerTable (which);
        return table != nullptr ? table->getValidationError()
                                : juce::String ("No layer table");
    }

    bool GuerreroWorkbench::layerTableAddRowForTest (int which)
    {
        auto* table = layerTable (which);
        if (table == nullptr)
            return false;
        table->addRow();
        return true;
    }

    bool GuerreroWorkbench::layerTableRemoveRowForTest (int which, int row)
    {
        auto* table = layerTable (which);
        return table != nullptr && table->removeRowAt (row);
    }

    bool GuerreroWorkbench::layerTableDuplicateRowForTest (int which, int row)
    {
        auto* table = layerTable (which);
        if (table == nullptr || row < 0 || row >= table->getRowCount())
            return false;
        table->selectRow (row);
        return table->duplicateSelectedRow();
    }

    bool GuerreroWorkbench::applyLayerTableForTest (int which, juce::String& error)
    {
        auto* table = layerTable (which);
        if (table == nullptr)
        {
            error = "No layer table";
            return false;
        }
        if (! table->validate (error))
        {
            table->setError (error);
            return false;
        }
        const auto text = table->getText();
        bool ok = false;
        switch (which)
        {
            case 0: ok = applyMeters (text, error); break;
            case 1: ok = applyPhrases (text, error); break;
            case 2: ok = applyGrids (text, error); break;
            case 3: ok = applySegments (text, error); break;
            default: ok = false; break;
        }
        if (! ok)
        {
            table->setError (error);
            return false;
        }
        table->clearError();
        refreshFromDocument();
        if (onDocumentEdited != nullptr)
            onDocumentEdited();
        return true;
    }

    int GuerreroWorkbench::directWritableTextEditorCountForTest() const
    {
        int count = 0;
        for (int i = 0; i < getNumChildComponents(); ++i)
            if (auto* editor = dynamic_cast<juce::TextEditor*> (getChildComponent (i)))
                if (! editor->isReadOnly())
                    ++count;
        return count;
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

    bool GuerreroWorkbench::buildRealisation (
        int threadIndex, const juce::String& gridText, const juce::String& yacenteText,
        int policy, const juce::String& seedText,
        guerrero::RhythmicRealizationResult& out, juce::String& error,
        guerrero::RhythmicAddress* address) const
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "no Guerrero composition is loaded";
            return false;
        }

        const auto& c = document->composition();
        if (threadIndex < 0 || threadIndex >= (int) c.threads.size())
        {
            error = "no thread selected";
            return false;
        }
        if (c.threads[(size_t) threadIndex].voiceId == 0)
        {
            error = "the thread has no voice assignment (set one in the Voices tab)";
            return false;
        }

        juce::StringArray gridTokens;
        gridTokens.addTokens (gridText, " ,\t", "");
        gridTokens.removeEmptyStrings();
        if (gridTokens.size() != 4)
        {
            error = "the grid needs four subdivisions (4-32)";
            return false;
        }

        guerrero::RhythmGrid grid;
        grid.voiceId = c.threads[(size_t) threadIndex].voiceId;
        guerrero::RhythmGrid::MeasureGrid measure;
        measure.measure = 0;
        for (const auto& token : gridTokens)
        {
            const int n = token.getIntValue();
            if (n < 4 || n > 32)
            {
                error = "a subdivision is outside 4-32";
                return false;
            }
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
            const int colon = token.indexOfChar (':');
            const int units = (colon >= 0 ? token.substring (0, colon) : token).getIntValue();
            if (units < 1)
            {
                error = "a yacente count must be at least 1";
                return false;
            }
            double weight = 1.0;
            if (colon >= 0)
            {
                weight = token.substring (colon + 1).getDoubleValue();
                if (! (weight >= 0.0))
                {
                    error = "a yacente weight must be non-negative";
                    return false;
                }
            }
            sequence.durations.push_back ({ (uint32_t) units, weight });
        }
        if (sequence.durations.empty())
        {
            error = "the yacente sequence is empty";
            return false;
        }

        if (policy == 1)
            sequence.selectionPolicy = guerrero::DurationSelectionPolicy::RandomUniform;
        else if (policy == 2)
            sequence.selectionPolicy = guerrero::DurationSelectionPolicy::Weighted;
        if (sequence.selectionPolicy != guerrero::DurationSelectionPolicy::Explicit)
        {
            const auto seed = seedText.trim();
            if (seed.isEmpty())
            {
                error = "the random/weighted policy needs a seed";
                return false;
            }
            sequence.selectionSeed = static_cast<std::uint64_t> (seed.getLargeIntValue());
        }

        // The realisation validates its generated ids against the events the
        // composition already holds; start past them so a preview (or a
        // re-realise) does not collide with existing rhythm provenance.
        guerrero::RhythmicRealizationOptions options;
        options.firstEventId = 1;
        for (const auto& existing : c.events)
        {
            options.firstEventId = std::max (options.firstEventId,
                                             (guerrero::EventId) (existing.id + 1));
            if (existing.rhythmicProvenance.has_value())
                options.firstEventId = std::max (
                    options.firstEventId,
                    (guerrero::EventId) (existing.rhythmicProvenance->sequenceId + 1));
        }
        options.pitchCalibration = { 180.0, 72 };
        options.instrumentRange = { 0, 127, guerrero::InstrumentRangePolicy::Rest };

        out = guerrero::realizeThreadToEvents (
            c, c.threads[(size_t) threadIndex].id, grid, sequence, options);

        if (! out.success)
        {
            error = out.error;
            return false;
        }

        if (address != nullptr && ! out.resultant.durations.empty()
            && ! out.resultant.durations.front().components.empty())
        {
            const auto& component = out.resultant.durations.front().components.front();
            std::string addressError;
            if (! guerrero::addressOf (grid, component.measure, component.beat,
                                       component.firstSubdivision, *address, addressError))
                *address = {};
        }
        return true;
    }

    juce::String GuerreroWorkbench::previewRhythmAndMaterials (
        int threadIndex, const juce::String& gridText, const juce::String& yacenteText,
        int repeatCount, int policy, const juce::String& seedText)
    {
        guerrero::RhythmicRealizationResult realised;
        juce::String error;
        guerrero::RhythmicAddress address;
        if (! buildRealisation (threadIndex, gridText, yacenteText, policy, seedText,
                                realised, error, &address))
            return "Resultant: " + error;

        auto build = [&realised] (guerrero::MaterialType kind, int repeats)
        {
            guerrero::MaterialBehaviourOptions o;
            o.kind = kind;
            o.repeatCount = repeats;
            return guerrero::applyMaterialBehaviour (realised.events, o);
        };

        const auto counterpoint = build (guerrero::MaterialType::Counterpoint, 0);
        const auto held = build (guerrero::MaterialType::SustainedNotes, 0);
        const auto repeated = build (guerrero::MaterialType::RepeatedNotes, repeatCount);

        rhythmLanes.clear();
        if (counterpoint.success)
            rhythmLanes.push_back ({ "counterpoint", counterpoint.events });
        if (held.success)
            rhythmLanes.push_back ({ "held", held.events });
        if (repeated.success)
            rhythmLanes.push_back ({ "repeated", repeated.events });

        juce::String text;
        text << "Resultant: " << (int) realised.events.size() << " event(s)\n"
             << "counterpoint: " << (int) counterpoint.events.size() << " event(s)\n"
             << "held: " << (int) held.events.size() << " event(s)\n"
             << "repeated (x" << juce::String (juce::jmax (0, repeatCount)) << "): "
             << (int) repeated.events.size() << " event(s)";
        const auto& assignment = document->composition().threads[(size_t) threadIndex].rhythmicMaterial;
        text << "\n" << assignedMaterialPreview (assignment, realised.events);
        text << "\npolicy: " << (policy == 2 ? "weighted" : policy == 1 ? "random" : "explicit");
        if (address.tuplet > 0)
            text << "\naddress: m" << (int) address.measure
                 << " b" << (int) address.beat
                 << " t" << (int) address.tuplet
                 << " p" << (int) address.position
                 << " slot" << (juce::int64) address.accumulatedSlot;
        resized();
        repaint();
        return text;
    }

    int GuerreroWorkbench::eventCountForTest() const
    {
        return document != nullptr && document->hasDocument()
            ? (int) document->composition().events.size() : 0;
    }

    juce::String GuerreroWorkbench::eventListText() const
    {
        if (document == nullptr || ! document->hasDocument())
            return {};

        juce::StringArray parts;
        for (const auto& e : document->composition().events)
        {
            juce::String one = "Event " + juce::String ((juce::int64) e.id) + " @"
                             + juce::String (e.startTime.toDouble(), 3);
            if (e.articulation != 0 || e.flags != 0)
                one << " (art " << (int) e.articulation << ", flags " << (int) e.flags << ")";
            parts.add (one);
        }
        return parts.joinIntoString (" | ");
    }

    bool GuerreroWorkbench::addEvent (const juce::String& fields, juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }

        guerrero::MusicalEvent event;
        if (! parseEventFields (fields, event, error))
            return false;

        guerrero::EventId nextId = 1;
        for (const auto& existing : document->composition().events)
            nextId = juce::jmax (nextId, (guerrero::EventId) existing.id + 1);
        event.id = nextId;

        // The editor refuses an overlap (the engine allows hand-placed pairs to
        // overlap; a plain event list that does not is easier to reason about
        // and to realise).
        {
            const auto newEnd = event.startTime + event.duration;
            for (const auto& existing : document->composition().events)
            {
                const auto existingEnd = existing.startTime + existing.duration;
                if (! event.isGraceNote() && ! existing.isGraceNote()
                    && event.startTime < existingEnd && existing.startTime < newEnd)
                {
                    error = "the event overlaps an existing event";
                    return false;
                }
            }
        }

        // The engine requires a voice; an event created in the editor belongs
        // to the selected line (or the first line), not to voice 0.
        if (event.voiceId == 0)
        {
            const auto& threads = document->composition().threads;
            int ti = threadBox.getSelectedItemIndex();
            if (ti < 0 || ti >= (int) threads.size())
                ti = 0;
            event.voiceId = threads.empty() ? 1 : threads[(size_t) ti].voiceId;
            if (event.voiceId == 0)
                event.voiceId = 1;
        }

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& c, std::string& reason)
            {
                c.events.push_back (event);
                std::stable_sort (c.events.begin(), c.events.end(),
                                  [] (const guerrero::MusicalEvent& a,
                                      const guerrero::MusicalEvent& b)
                                  { return a.startTime < b.startTime; });
                (void) reason;
                return true;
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

    bool GuerreroWorkbench::editEvent (int index, const juce::String& fields,
                                       juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        if (index < 0 || index >= (int) document->composition().events.size())
        {
            error = "No event selected";
            return false;
        }

        guerrero::MusicalEvent edited;
        if (! parseEventFields (fields, edited, error,
                                document->composition().events[(size_t) index].isGraceNote()))
            return false;

        {
            const auto& events = document->composition().events;
            const auto editedEnd = edited.startTime + edited.duration;
            for (size_t i = 0; i < events.size(); ++i)
            {
                if ((int) i == index)
                    continue;
                const auto existingEnd = events[i].startTime + events[i].duration;
                if (! edited.isGraceNote() && ! events[i].isGraceNote()
                    && edited.startTime < existingEnd && events[i].startTime < editedEnd)
                {
                    error = "the event overlaps an existing event";
                    return false;
                }
            }
        }

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& c, std::string& reason)
            {
                auto& event = c.events[(size_t) index];
                event.startTime = edited.startTime;
                event.duration = edited.duration;
                event.pitch = edited.pitch;
                if (! upic::exactlyEqual (event.dynamics, edited.dynamics))
                    event.notationFlags &= (std::uint8_t) ~guerrero::MusicalEvent::kFlagHideDynamicMark;
                event.dynamics = edited.dynamics;
                event.articulation = edited.articulation;
                event.flags = edited.flags;
                event.rhythmicProvenance.reset();
                std::stable_sort (c.events.begin(), c.events.end(),
                                  [] (const guerrero::MusicalEvent& a,
                                      const guerrero::MusicalEvent& b)
                                  { return a.startTime < b.startTime; });
                (void) reason;
                return true;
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

    bool GuerreroWorkbench::deleteEvent (int index, juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        if (index < 0 || index >= (int) document->composition().events.size())
        {
            error = "No event selected";
            return false;
        }

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& c, std::string& reason)
            {
                c.events.erase (c.events.begin() + (long) index);
                (void) reason;
                return true;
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

    bool GuerreroWorkbench::realiseSelectedThreadToEvents (juce::String& error)
    {
        error.clear();
        if (! commitRhythmFields())
        {
            error = rhythmFieldsError;
            return false;
        }
        const int threadIndex = threadBox.getSelectedItemIndex();
        guerrero::RhythmicRealizationResult realised;
        if (! buildRealisation (threadIndex, gridText(),
                                yacenteText(), durationPolicyIndex(),
                                durationSeedField.getText(), realised, error))
            return false;

        const auto assignment = document->composition().threads[(size_t) threadIndex].rhythmicMaterial;
        if (assignment.kind != guerrero::MaterialType::Counterpoint)
        {
            auto result = guerrero::applyMaterialBehaviour (realised.events, materialOptions (assignment));
            if (! result.success)
            {
                error = "Material " + juce::String (materialLetter (assignment.kind))
                      + ": " + juce::String (result.message);
                return false;
            }

            // A merge or split invalidates the original sequence's per-cell
            // provenance. Exact beat times and the thread/voice links survive.
            if (result.events.size() != realised.events.size())
            {
                for (auto& event : result.events)
                    event.rhythmicProvenance.reset();
                realised.events = std::move (result.events);
            }
        }

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& c, std::string& reason)
            {
                c.events = std::move (realised.events);
                std::stable_sort (c.events.begin(), c.events.end(),
                                  [] (const guerrero::MusicalEvent& a,
                                      const guerrero::MusicalEvent& b)
                                  { return a.startTime < b.startTime; });
                (void) reason;
                return true;
            },
            failure, "Realise thread with rhythmic material");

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

    bool GuerreroWorkbench::setMaterialAssignment (int threadIndex, int kind, int repeats)
    {
        if (document == nullptr || ! document->hasDocument()
            || threadIndex < 0 || threadIndex >= (int) document->composition().threads.size()
            || kind < 0 || kind > (int) guerrero::MaterialType::RepeatedNotes)
            return false;

        const auto type = static_cast<guerrero::MaterialType> (kind);
        const guerrero::RhythmicMaterialAssignment assignment {
            type, type == guerrero::MaterialType::RepeatedNotes ? repeats : 0 };
        if (! assignment.isValid())
            return false;

        const auto& current = document->composition().threads[(size_t) threadIndex].rhythmicMaterial;
        if (current.kind == assignment.kind && current.repeats == assignment.repeats)
            return true;

        std::string failure;
        if (! document->editComposition ([&] (guerrero::Composition& c, std::string&)
            {
                c.threads[(size_t) threadIndex].rhythmicMaterial = assignment;
                return true;
            }, failure, "Assign rhythmic material"))
            return false;

        loadMaterialAssignment();
        if (onDocumentEdited != nullptr)
            onDocumentEdited();
        return true;
    }

    void GuerreroWorkbench::loadMaterialAssignment()
    {
        const int index = threadBox.getSelectedItemIndex();
        const bool available = document != nullptr && document->hasDocument()
                            && index >= 0 && index < (int) document->composition().threads.size();
        materialBox.setEnabled (available);
        assignButton.setEnabled (available);
        if (! available)
        {
            materialBox.setSelectedItemIndex (-1, juce::dontSendNotification);
            materialResult.setText ({}, juce::dontSendNotification);
            return;
        }
        const auto& assignment = document->composition().threads[(size_t) index].rhythmicMaterial;
        materialBox.setSelectedItemIndex ((int) assignment.kind, juce::dontSendNotification);
        if (assignment.kind == guerrero::MaterialType::RepeatedNotes)
            repeatField.setValue ((double) assignment.repeats, false);
        materialResult.setText (materialAssignmentText(), juce::dontSendNotification);
    }

    juce::String GuerreroWorkbench::materialAssignmentText() const
    {
        if (document == nullptr || ! document->hasDocument())
            return {};

        juce::StringArray parts;
        for (const auto& thread : document->composition().threads)
        {
            const auto& assignment = thread.rhythmicMaterial;
            auto text = "Thread " + juce::String (thread.id) + ": " + juce::String (materialLetter (assignment.kind));
            if (assignment.kind == guerrero::MaterialType::RepeatedNotes)
                text += assignment.repeats == 0 ? " (rhythmic units)"
                                                : " (x" + juce::String (assignment.repeats) + ")";
            parts.add (text);
        }

        return parts.joinIntoString (" | ");
    }

    juce::String GuerreroWorkbench::previewAssignedMaterial (int threadIndex)
    {
        guerrero::RhythmicRealizationResult realised;
        juce::String error;
        if (! buildRealisation (threadIndex, gridText(), yacenteText(), durationPolicyIndex(),
                                durationSeedField.getText(), realised, error))
            return "Assigned: " + error;
        return assignedMaterialPreview (document->composition().threads[(size_t) threadIndex].rhythmicMaterial,
                                        realised.events);
    }

    juce::String GuerreroWorkbench::threadListText() const
    {
        if (document == nullptr || ! document->hasDocument())
            return {};

        juce::StringArray parts;
        for (const auto& t : document->composition().threads)
            parts.add ("Thread " + juce::String (t.id));
        return parts.joinIntoString (" | ");
    }

    juce::String GuerreroWorkbench::massListText() const
    {
        if (document == nullptr || ! document->hasDocument())
            return {};

        juce::StringArray parts;
        for (const auto& m : document->composition().masses)
            parts.add ("Mass " + juce::String (m.id));
        return parts.joinIntoString (" | ");
    }

    bool GuerreroWorkbench::applyTransform (int threadIndex, int kind,
                                            const juce::String& params, juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        if (threadIndex < 0 || threadIndex >= (int) document->composition().threads.size())
        {
            error = "No thread selected";
            return false;
        }

        juce::StringArray tokens;
        tokens.addTokens (params, " ,\t", "");
        tokens.removeEmptyStrings();

        guerrero::ThreadTransform op;
        juce::String description;

        switch (kind)
        {
            case 0:
            {
                const double center = tokens.isEmpty() ? std::log2 (440.0)
                                                       : tokens[0].getDoubleValue();
                op = guerrero::InvertPitchTransform{ center };
                description = "invert " + juce::String (center);
                break;
            }
            case 1:
                op = guerrero::RetrogradeTimeTransform{};
                description = "retrograde";
                break;
            case 2:
                if (tokens.size() < 2)
                {
                    error = "compress pitch needs an anchor and a scale";
                    return false;
                }
                op = guerrero::CompressPitchTransform{ tokens[0].getDoubleValue(),
                                                       tokens[1].getDoubleValue() };
                description = "compress " + tokens[0] + " x" + tokens[1];
                break;
            case 3:
                if (tokens.size() < 2)
                {
                    error = "scale time needs an anchor and a scale";
                    return false;
                }
                op = guerrero::ScaleTimeTransform{ tokens[0].getDoubleValue(),
                                                   tokens[1].getDoubleValue() };
                description = "scale time " + tokens[0] + " x" + tokens[1];
                break;
            case 4:
                if (tokens.isEmpty())
                {
                    error = "transpose needs a semitone count";
                    return false;
                }
                op = guerrero::TransposeTransform{ tokens[0].getIntValue() };
                description = "transpose " + juce::String (tokens[0].getIntValue());
                break;
            default:
                error = "Unknown transform";
                return false;
        }

        std::string why;
        if (! guerrero::validateThreadTransformParameters (op, why))
        {
            error = juce::String (why);
            return false;
        }

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& c, std::string& reason)
            {
                auto& thread = c.threads[(size_t) threadIndex];

                // In place: the thread keeps its identity (masses and seeds
                // reference it), so the geometry is transformed directly.
                auto knots = thread.knots;
                std::string whyOp;
                if (! guerrero::applyThreadTransform (knots, op, whyOp))
                {
                    reason = whyOp;
                    return false;
                }

                thread.knots = std::move (knots);
                thread.transformOperations.push_back (op);
                thread.transformStack.push_back (description.toStdString());
                thread.transformMode = guerrero::ThreadTransformMode::Baked;
                return true;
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

    bool GuerreroWorkbench::undoEdit (juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        if (! document->undo())
        {
            error = "Nothing to undo";
            return false;
        }

        refreshFromDocument();
        if (onDocumentEdited != nullptr)
            onDocumentEdited();
        return true;
    }

    bool GuerreroWorkbench::applyMass (int massIndex, const juce::String& fields,
                                       juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        if (massIndex < 0 || massIndex >= (int) document->composition().masses.size())
        {
            error = "No mass selected";
            return false;
        }

        juce::StringArray tokens;
        tokens.addTokens (fields, " ,\t", "");
        tokens.removeEmptyStrings();
        if (tokens.size() < 5)
        {
            error = "a mass needs start, duration, time scale, pitch scale and a thread id";
            return false;
        }

        const double start = tokens[0].getDoubleValue();
        const double duration = tokens[1].getDoubleValue();
        const double timeScale = tokens[2].getDoubleValue();
        const double pitchScale = tokens[3].getDoubleValue();

        if (! (duration > 0.0) || ! std::isfinite (timeScale) || ! std::isfinite (pitchScale))
        {
            error = "the mass window or its scales are not valid";
            return false;
        }

        std::vector<guerrero::ThreadId> threadIds;
        for (int i = 4; i < tokens.size(); ++i)
        {
            const auto id = (guerrero::ThreadId) tokens[i].getLargeIntValue();
            if (id == guerrero::kInvalidId)
            {
                error = "a mass reference is not a valid thread id";
                return false;
            }
            threadIds.push_back (id);
        }

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& c, std::string& reason)
            {
                auto& mass = c.masses[(size_t) massIndex];
                mass.startTime = guerrero::RationalBeatTime ((int64_t) std::llround (start), 1);
                mass.duration = guerrero::RationalBeatTime ((int64_t) std::llround (duration), 1);
                mass.timeScale = timeScale;
                mass.pitchScale = pitchScale;
                mass.threadIds = threadIds;
                (void) reason;
                return true;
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

    juce::String GuerreroWorkbench::previewMass (int massIndex)
    {
        if (document == nullptr || ! document->hasDocument())
            return "Mass: no Guerrero composition is loaded";
        if (massIndex < 0 || massIndex >= (int) document->composition().masses.size())
            return "Mass: no mass selected";

        const auto& c = document->composition();
        const auto realised = guerrero::realizeSoundMass (c.masses[(size_t) massIndex], c);
        if (! realised.success)
            return "Mass: " + juce::String (realised.message);

        massLines.clear();
        for (const auto& instance : realised.instances)
            massLines.push_back (instance.geometry.knots);
        resized();
        repaint();

        double first = std::numeric_limits<double>::infinity();
        double last = -std::numeric_limits<double>::infinity();
        double low = std::numeric_limits<double>::infinity();
        double high = -std::numeric_limits<double>::infinity();

        for (const auto& instance : realised.instances)
            for (const auto& knot : instance.geometry.knots)
            {
                first = std::min (first, knot.time);
                last = std::max (last, knot.time);
                low = std::min (low, knot.log2Hz);
                high = std::max (high, knot.log2Hz);
            }

        const double span = last > first ? last - first : 0.0;
        const double ambitus = high > low ? (high - low) * 12.0 : 0.0;
        const double ratio = ambitus > 1.0e-9 ? span / ambitus : 0.0;

        return "Mass: " + juce::String ((int) realised.instances.size()) + " instance(s), span "
               + juce::String (span, 3) + " beats, ambitus " + juce::String (ambitus, 2)
               + " semitones, ratio " + juce::String (ratio, 3);
    }

    juce::String GuerreroWorkbench::planSections (int totalMeasures,
                                                   const juce::String& weights)
    {
        juce::StringArray tokens;
        tokens.addTokens (weights, " ,\t", "");
        tokens.removeEmptyStrings();

        guerrero::FormalPlanRequest request;
        request.totalMeasures = (uint32_t) juce::jmax (0, totalMeasures);
        for (const auto& token : tokens)
            request.weights.push_back (token.getDoubleValue());

        const auto plan = guerrero::planFormalSections (request);
        if (! plan.success)
            return "Plan: " + juce::String (plan.message);

        juce::String text = "Plan: " + juce::String ((int) plan.sections.size()) + " section(s):";
        for (const auto& section : plan.sections)
            text << " " << (int) section.measureCount;
        return text;
    }

    bool GuerreroWorkbench::applySection (int sectionIndex, const juce::String& fields,
                                          juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        if (sectionIndex < 0 || sectionIndex >= (int) document->composition().sections.size())
        {
            error = "No section selected";
            return false;
        }

        juce::StringArray tokens;
        tokens.addTokens (fields, " ,\t", "");
        tokens.removeEmptyStrings();
        if (tokens.size() < 4)
        {
            error = "a section needs a name, start, duration and a mass id";
            return false;
        }

        const auto name = tokens[0].toStdString();
        const double start = tokens[1].getDoubleValue();
        const double duration = tokens[2].getDoubleValue();
        if (! (duration > 0.0))
        {
            error = "the section duration must be positive";
            return false;
        }

        std::vector<guerrero::MassId> massIds;
        for (int i = 3; i < tokens.size(); ++i)
        {
            const auto id = (guerrero::MassId) tokens[i].getLargeIntValue();
            if (id == guerrero::kInvalidId)
            {
                error = "a section reference is not a valid mass id";
                return false;
            }
            massIds.push_back (id);
        }

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& c, std::string& reason)
            {
                auto& section = c.sections[(size_t) sectionIndex];
                section.name = name;
                section.startTime = guerrero::RationalBeatTime ((int64_t) std::llround (start), 1);
                section.duration = guerrero::RationalBeatTime ((int64_t) std::llround (duration), 1);
                section.massIds = massIds;
                (void) reason;
                return true;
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

    juce::String GuerreroWorkbench::oleadaScheduleText() const
    {
        return scheduleText (guerrero::oleadaTextureSchedule());
    }

    juce::String GuerreroWorkbench::validateSchedule (const juce::String& scheduleTextIn,
                                                      int totalMeasures)
    {
        guerrero::TextureSchedule schedule;
        juce::String error;
        if (! parseScheduleText (scheduleTextIn, schedule, error))
            return "Schedule: " + error;

        const auto options = guerrero::oleadaTextureOptions();
        const auto r = guerrero::realizeTextureSchedule (
            schedule, options, (uint32_t) juce::jmax (0, totalMeasures));

        if (! r.success)
            return "Schedule: " + juce::String (r.message);

        juce::String text = "Schedule: " + juce::String ((int) r.segments.size()) + " segment(s)";
        for (const auto& segment : r.segments)
            text << " [" << (int) segment.startMeasure << "+" << (int) segment.measures << "]";
        return text;
    }

    juce::String GuerreroWorkbench::provenanceText (const juce::String& scheduleTextIn)
    {
        guerrero::TextureSchedule schedule;
        juce::String error;
        if (! parseScheduleText (scheduleTextIn, schedule, error))
            return "Provenance: " + error;

        guerrero::GenerationProvenance provenance;
        provenance.algorithmVersion = "a4.1+a6.4";
        provenance.schedule = schedule;
        provenance.texture = guerrero::oleadaTextureOptions();

        if (document != nullptr && document->hasDocument())
            for (const auto& thread : document->composition().threads)
                provenance.assignments.push_back ({thread.id, thread.rhythmicMaterial.kind});

        provenance.materials.kind = guerrero::MaterialType::Counterpoint;
        provenance.contentHash = guerrero::generationProvenanceHash (provenance);
        return juce::String (guerrero::generationProvenanceToText (provenance));
    }

    bool GuerreroWorkbench::triggerAction (int index)
    {
        std::function<void()>* action = nullptr;
        switch (index)
        {
            case 0: action = &onProjectThreads; break;
            case 1: action = &onProjectForm; break;
            case 2: action = &onProjectEvents; break;
            case 3: action = &onRebake; break;
            case 4: action = &onExport; break;
            case 5: action = &onLoadDocument; break;
            case 6: action = &onSaveDocument; break;
            case 7: action = &onUndoDocument; break;
            case 8: action = &onRedoDocument; break;
            case 9: action = &onFreezeProjection; break;
            case 10: action = &onAdoptArcs; break;
            case 11: action = &onImportStation; break;
            default: return false;
        }

        if (*action == nullptr)
            return false;

        (*action)();
        return true;
    }

    juce::TextButton& GuerreroWorkbench::actionButton (int index)
    {
        switch (index)
        {
            case 0: return actionThreads;
            case 1: return actionForm;
            case 2: return actionEvents;
            case 3: return actionRebake;
            case 4: return actionExport;
            case 5: return actionLoad;
            case 6: return actionSave;
            case 7: return actionUndo;
            case 8: return actionRedo;
            case 9: return actionFreeze;
            case 11: return actionImportStation;
            default: return actionAdopt;
        }
    }

    void GuerreroWorkbench::updateActionStates()
    {
        const bool hasDoc = document != nullptr && document->hasDocument();

        // Load is always offered: it is how a document gets here in the first
        // place. Everything else needs something to act on.
        actionLoad.setEnabled (true);
        actionSave.setEnabled (hasDoc);
        actionUndo.setEnabled (hasDoc && document->canUndo());
        actionRedo.setEnabled (hasDoc && document->canRedo());
        actionFreeze.setEnabled (hasDoc);
        actionAdopt.setEnabled (hasDoc);
        actionThreads.setEnabled (hasDoc);
        actionForm.setEnabled (hasDoc);
        actionEvents.setEnabled (hasDoc);

        // The freeze button is the toggle, so its label says which way it goes.
        actionFreeze.setButtonText (status.frozen ? "Unfreeze" : "Freeze");

        // The re-bake carries the count it would replace, like the File entry
        // it replaces; with nothing stale there is nothing to press it for.
        actionRebake.setEnabled (status.staleArcs > 0);
        actionRebake.setButtonText (status.staleArcs > 0
            ? "Re-bake (" + juce::String (status.staleArcs) + ")"
            : "Re-bake");
    }

    bool GuerreroWorkbench::addCurve (int kind, juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }

        const auto& c = document->composition();
        if (kind == 1 && c.envelopes.empty())
        {
            error = "A seed needs an envelope to lower-bound it; add an envelope first";
            return false;
        }
        if (kind == 2 && c.seeds.empty())
        {
            error = "A thread needs a seed; add a seed first";
            return false;
        }

        guerrero::CurveId nextId = 1;
        for (const auto& e : c.envelopes) nextId = juce::jmax (nextId, (guerrero::CurveId) e.id + 1);
        for (const auto& s : c.seeds) nextId = juce::jmax (nextId, (guerrero::CurveId) s.id + 1);
        for (const auto& t : c.threads) nextId = juce::jmax (nextId, (guerrero::CurveId) t.id + 1);

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& composition, std::string& reason)
            {
                (void) reason;
                if (kind == 0)
                {
                    guerrero::EnvelopeCurve e;
                    e.id = nextId;
                    e.name = "Env " + std::to_string (nextId);
                    e.knots = { guerrero::CurveKnot{ 0.0, std::log2 (440.0), 1.0, 0 } };
                    composition.envelopes.push_back (std::move (e));
                }
                else if (kind == 1)
                {
                    guerrero::SeedCurve s;
                    s.id = nextId;
                    s.name = "Seed " + std::to_string (nextId);
                    s.lowerEnvelopeId = composition.envelopes.front().id;
                    s.knots = { guerrero::CurveKnot{ 0.0, std::log2 (440.0), 1.0, 0 } };
                    composition.seeds.push_back (std::move (s));
                }
                else
                {
                    // A thread without a voice cannot be realised. Assign the
                    // next free voice so Add thread produces a usable thread.
                    int nextVoice = 1;
                    for (const auto& existing : composition.threads)
                        nextVoice = juce::jmax (nextVoice, (int) existing.voiceId + 1);

                    guerrero::Thread t;
                    t.id = nextId;
                    t.name = "Thread " + std::to_string (nextId);
                    t.sourceSeedId = composition.seeds.front().id;
                    t.voiceId = static_cast<decltype (t.voiceId)> (nextVoice);
                    t.knots = { guerrero::CurveKnot{ 0.0, std::log2 (220.0), 1.0, 0 } };
                    composition.threads.push_back (std::move (t));
                }
                return true;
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

    bool GuerreroWorkbench::deleteCurve (int curveIndex, juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        if (curveIndex < 0)
        {
            error = "No curve selected";
            return false;
        }

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& c, std::string& reason)
            {
                int index = 0;
                for (size_t i = 0; i < c.envelopes.size(); ++i)
                    if (index++ == curveIndex) { c.envelopes.erase (c.envelopes.begin() + (long) i); return true; }
                for (size_t i = 0; i < c.seeds.size(); ++i)
                    if (index++ == curveIndex) { c.seeds.erase (c.seeds.begin() + (long) i); return true; }
                for (size_t i = 0; i < c.threads.size(); ++i)
                    if (index++ == curveIndex) { c.threads.erase (c.threads.begin() + (long) i); return true; }

                reason = "the curve no longer exists";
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

    bool GuerreroWorkbench::sendSeedToVoices (int seedIndex, int voiceCount,
                                              juce::String& error)
    {
        error.clear();
        if (document == nullptr || ! document->hasDocument())
        {
            error = "No Guerrero composition is loaded";
            return false;
        }
        if (seedIndex < 0 || seedIndex >= (int) document->composition().seeds.size())
        {
            error = "No seed selected";
            return false;
        }
        if (voiceCount < 1 || voiceCount > 32)
        {
            error = "The voice count must be 1-32";
            return false;
        }

        const auto& c = document->composition();
        guerrero::ThreadId nextId = 1;
        for (const auto& t : c.threads) nextId = juce::jmax (nextId, (guerrero::ThreadId) t.id + 1);

        std::string failure;
        const bool ok = document->editComposition (
            [&] (guerrero::Composition& composition, std::string& reason)
            {
                const auto seed = composition.seeds[(size_t) seedIndex];
                for (int v = 0; v < voiceCount; ++v)
                {
                    auto derived = guerrero::deriveThread (
                        seed, nextId++, "voice " + std::to_string (v + 1));
                    if (! derived.success)
                    {
                        reason = derived.error;
                        return false;
                    }
                    derived.thread.voiceId = (guerrero::VoiceId) (v + 1);
                    composition.threads.push_back (std::move (derived.thread));
                }
                return true;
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

    bool GuerreroWorkbench::hasCurvePreview() const
    {
        if (document == nullptr || ! document->hasDocument())
            return false;

        const int wanted = curveBox.getSelectedItemIndex();
        if (wanted < 0)
            return false;

        const auto& c = document->composition();
        int index = 0;
        for (const auto& e : c.envelopes) { if (index++ == wanted) return ! e.knots.empty(); }
        for (const auto& s : c.seeds)     { if (index++ == wanted) return ! s.knots.empty(); }
        for (const auto& t : c.threads)   { if (index++ == wanted) return ! t.knots.empty(); }
        return false;
    }

    void GuerreroWorkbench::drawCurvePreview (juce::Graphics& g) const
    {
        if (document == nullptr || ! document->hasDocument()
            || previewArea.getHeight() <= 0)
            return;

        const auto& c = document->composition();
        const std::vector<guerrero::CurveKnot>* knots = nullptr;
        int index = 0;
        const int wanted = curveBox.getSelectedItemIndex();
        for (const auto& e : c.envelopes) { if (index++ == wanted) { knots = &e.knots; break; } }
        if (knots == nullptr) for (const auto& s : c.seeds) { if (index++ == wanted) { knots = &s.knots; break; } }
        if (knots == nullptr) for (const auto& t : c.threads) { if (index++ == wanted) { knots = &t.knots; break; } }
        if (knots == nullptr || knots->empty())
            return;

        auto area = previewArea.toFloat().reduced (6.0f);
        g.setColour (juce::Colour (wb::look().canvasFill));
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (juce::Colour (wb::look().canvasBorder));
        g.drawRoundedRectangle (area, 4.0f, 1.0f);

        double minT = knots->front().time, maxT = knots->front().time;
        double minL = knots->front().log2Hz, maxL = knots->front().log2Hz;
        for (const auto& k : *knots)
        {
            minT = std::min (minT, k.time);
            maxT = std::max (maxT, k.time);
            minL = std::min (minL, k.log2Hz);
            maxL = std::max (maxL, k.log2Hz);
        }
        if (maxT - minT < 1.0e-9) maxT = minT + 1.0;
        if (maxL - minL < 1.0e-9) maxL = minL + 0.25;

        auto toPoint = [&] (const guerrero::CurveKnot& k)
        {
            const float x = area.getX() + (float) ((k.time - minT) / (maxT - minT)) * area.getWidth();
            const float y = area.getBottom()
                          - (float) ((k.log2Hz - minL) / (maxL - minL)) * area.getHeight();
            return juce::Point<float> (x, y);
        };

        juce::Path path;
        path.startNewSubPath (toPoint (knots->front()));
        for (size_t i = 1; i < knots->size(); ++i)
            path.lineTo (toPoint ((*knots)[i]));

        g.setColour (juce::Colour (wb::series().colours[0]));
        g.strokePath (path, juce::PathStrokeType (1.8f));
    }

    void GuerreroWorkbench::setStatus (Status newStatus)
    {
        status = std::move (newStatus);
        documentLine.setText (status.document, juce::dontSendNotification);
        projectionLine.setText (status.projection, juce::dontSendNotification);
        autosaveLine.setText (status.autosave, juce::dontSendNotification);
        updateActionStates();
    }

    juce::String GuerreroWorkbench::statusText() const
    {
        return status.document + "\n" + status.projection
               + (status.autosave.isNotEmpty() ? "\n" + status.autosave : juce::String());
    }

    void GuerreroWorkbench::updatePlaceholder()
    {
        static const char* const planned[kTabCount] =
        {
            "",   // Geometry: real controls
            "",   // Rhythm: real controls
            "",
            "",
            "",
            ""
        };
        placeholder.setText (planned[currentTab], juce::dontSendNotification);
        placeholder.setVisible (currentTab >= 2 && currentTab <= 4);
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

    void GuerreroWorkbench::drawRhythmCanvas (juce::Graphics& g) const
    {
        if (rhythmCanvas.getHeight() <= 0 || rhythmLanes.empty())
            return;

        auto area = rhythmCanvas.toFloat().reduced (6.0f);
        g.setColour (juce::Colour (wb::look().canvasFill));
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (juce::Colour (wb::look().canvasBorder));
        g.drawRoundedRectangle (area, 4.0f, 1.0f);

        double maxEnd = 0.0;
        for (const auto& lane : rhythmLanes)
            for (const auto& e : lane.events)
                maxEnd = std::max (maxEnd,
                                   e.startTime.toDouble() + e.duration.toDouble());
        if (maxEnd <= 0.0)
            return;

        const float laneHeight = area.getHeight() / (float) rhythmLanes.size();
        static const int seriesIndex[3] = { 1, 0, 2 };
        const auto& series = wb::series();

        for (size_t i = 0; i < rhythmLanes.size(); ++i)
        {
            const auto& lane = rhythmLanes[i];
            const float top = area.getY() + laneHeight * (float) i;
            const float bar = juce::jmax (2.0f, laneHeight * 0.55f);

            g.setColour (juce::Colour (wb::look().gridLine));
            g.drawLine (area.getX(), top + laneHeight, area.getRight(), top + laneHeight, 0.6f);

            g.setColour (juce::Colour (series.colours[seriesIndex[i % 3]]));
            for (const auto& e : lane.events)
            {
                const float x0 = area.getX()
                    + (float) (e.startTime.toDouble() / maxEnd) * area.getWidth();
                const float x1 = area.getX()
                    + (float) ((e.startTime.toDouble() + e.duration.toDouble()) / maxEnd)
                      * area.getWidth();
                g.fillRect (juce::Rectangle<float> (x0, top + (laneHeight - bar) * 0.5f,
                                                    juce::jmax (1.5f, x1 - x0), bar));
            }
        }
    }

    void GuerreroWorkbench::drawMassCanvas (juce::Graphics& g) const
    {
        if (massCanvas.getHeight() <= 0 || massLines.empty())
            return;

        auto area = massCanvas.toFloat().reduced (6.0f);
        g.setColour (juce::Colour (wb::look().canvasFill));
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (juce::Colour (wb::look().canvasBorder));
        g.drawRoundedRectangle (area, 4.0f, 1.0f);

        // Placement as a whole: every instance shares the bounds, so the
        // relative offsets and the aggregate ambitus are visible.
        double first = std::numeric_limits<double>::infinity();
        double last = -std::numeric_limits<double>::infinity();
        double low = std::numeric_limits<double>::infinity();
        double high = -std::numeric_limits<double>::infinity();
        for (const auto& line : massLines)
            for (const auto& knot : line)
            {
                first = std::min (first, knot.time);
                last = std::max (last, knot.time);
                low = std::min (low, knot.log2Hz);
                high = std::max (high, knot.log2Hz);
            }
        if (! (last > first) || ! (high > low))
            return;

        static const int seriesIndex[4] = { 0, 1, 2, 3 };
        const auto& series = wb::series();

        for (size_t i = 0; i < massLines.size(); ++i)
        {
            const auto& line = massLines[i];
            if (line.empty())
                continue;

            juce::Path path;
            auto point = [&] (const guerrero::CurveKnot& k)
            {
                const float x = area.getX()
                    + (float) ((k.time - first) / (last - first)) * area.getWidth();
                const float y = area.getBottom()
                    - (float) ((k.log2Hz - low) / (high - low)) * area.getHeight();
                return juce::Point<float> (x, y);
            };

            path.startNewSubPath (point (line.front()));
            for (size_t k = 1; k < line.size(); ++k)
                path.lineTo (point (line[k]));

            g.setColour (juce::Colour (series.colours[seriesIndex[i % 4]]));
            g.strokePath (path, juce::PathStrokeType (1.6f));
        }
    }

    void GuerreroWorkbench::drawEventsCanvas (juce::Graphics& g) const
    {
        if (eventsCanvas.getHeight() <= 0 || document == nullptr || ! document->hasDocument())
            return;

        const auto& events = document->composition().events;
        auto area = eventsCanvas.toFloat().reduced (6.0f);

        g.setColour (juce::Colour (wb::look().canvasFill));
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (juce::Colour (wb::look().canvasBorder));
        g.drawRoundedRectangle (area, 4.0f, 1.0f);

        if (events.empty())
            return;

        // The roll: time across, quarter-tone pitch up. A rest sits on the
        // floor so the list's rests are visible too.
        double maxEnd = 0.0;
        int lowPitch = 0, highPitch = 0;
        bool havePitch = false;
        for (const auto& e : events)
        {
            maxEnd = std::max (maxEnd, e.startTime.toDouble() + e.duration.toDouble());
            if (e.pitch.has_value())
            {
                lowPitch = havePitch ? std::min (lowPitch, e.pitch->value) : e.pitch->value;
                highPitch = havePitch ? std::max (highPitch, e.pitch->value) : e.pitch->value;
                havePitch = true;
            }
        }
        if (maxEnd <= 0.0)
            maxEnd = 1.0;
        if (highPitch <= lowPitch)
            highPitch = lowPitch + 1;

        const float floorY = area.getBottom() - 3.0f;
        const float topY = area.getY() + 3.0f;
        const float barHeight = juce::jmax (2.0f, (floorY - topY) / 8.0f);

        g.setColour (juce::Colour (wb::look().gridLine));
        g.drawLine (area.getX(), floorY, area.getRight(), floorY, 0.6f);

        for (const auto& e : events)
        {
            const float x0 = area.getX()
                + (float) (e.startTime.toDouble() / maxEnd) * area.getWidth();
            const float x1 = area.getX()
                + (float) ((e.startTime.toDouble() + e.duration.toDouble()) / maxEnd)
                  * area.getWidth();

            if (! e.pitch.has_value())
            {
                g.setColour (juce::Colour (wb::look().rest));
                g.fillRect (juce::Rectangle<float> (x0, floorY - 2.0f,
                                                    juce::jmax (1.5f, x1 - x0), 2.0f));
                continue;
            }

            const float y = floorY - barHeight
                - (float) (e.pitch->value - lowPitch) / (float) (highPitch - lowPitch)
                  * (floorY - topY - barHeight);

            // Dynamics shade the bar; articulation marks it.
            const float shade = (float) juce::jlimit (0.35, 1.0, e.dynamics);
            g.setColour (juce::Colour (wb::series().colours[0]).withMultipliedBrightness (shade));
            g.fillRect (juce::Rectangle<float> (x0, y, juce::jmax (1.5f, x1 - x0), barHeight));

            if (e.articulation != 0 || e.flags != 0)
            {
                g.setColour (juce::Colour (wb::series().colours[2]));
                g.fillRect (juce::Rectangle<float> (x0, y, 2.0f, barHeight));
            }
        }
    }

    void GuerreroWorkbench::paint (juce::Graphics& g)
    {
        g.fillAll (juce::Colour (wb::look().backdrop));

        const auto panel = getLocalBounds().reduced (srf::workbenchPanelMargin);
        g.setColour (juce::Colour (wb::look().panelFill));
        g.fillRoundedRectangle (panel.toFloat(), 8.0f);
        g.setColour (juce::Colour (wb::look().panelBorder));
        g.drawRoundedRectangle (panel.toFloat().reduced (0.5f), 8.0f, 1.0f);

        if (currentTab == 0)
            drawCurvePreview (g);
        else if (currentTab == 1)
        {
            drawRhythmCanvas (g);
            drawEventsCanvas (g);
        }
        else if (currentTab == 3)
            drawMassCanvas (g);
    }

    void GuerreroWorkbench::layoutGeometry (juce::Rectangle<int> area)
    {
        auto top = area.removeFromTop (srf::workbenchEditorRow);
        curveBox.setBounds (top.removeFromLeft (200));
        top.removeFromLeft (met::rowGap);
        addEnvButton.setBounds (top.removeFromLeft (110).reduced (srf::workbenchFieldInsetX,
                                                                 srf::workbenchInset));
        addSeedButton.setBounds (top.removeFromLeft (90).reduced (srf::workbenchFieldInsetX,
                                                                  srf::workbenchInset));
        addThreadButton.setBounds (top.removeFromLeft (100).reduced (srf::workbenchFieldInsetX,
                                                                    srf::workbenchInset));
        top.removeFromLeft (met::rowGap);
        deleteCurveButton.setBounds (top.removeFromLeft (110).reduced (srf::workbenchFieldInsetX,
                                                                       srf::workbenchInset));

        if (hasCurvePreview())
        {
            area.removeFromTop (met::rowGap);
            previewArea = area.removeFromTop (juce::jmin (90, area.getHeight() / 4));
            area.removeFromTop (met::rowGap);
        }
        else
        {
            previewArea = {};
        }

        auto bottom = area.removeFromBottom (srf::workbenchActionRow);
        applyKnotsButton.setBounds (bottom.removeFromRight (130));
        errorLabel.setBounds (bottom);

        knotsTable.setBounds (area);
    }

    void GuerreroWorkbench::layoutRhythm (juce::Rectangle<int> area)
    {
        auto top = area.removeFromTop (srf::workbenchEditorRow);
        threadBox.setBounds (top.removeFromLeft (juce::jmin (220, top.getWidth() / 3)));
        top.removeFromLeft (met::wideGap);
        previewButton.setBounds (top.removeFromLeft (100));

        area.removeFromTop (met::rowGap);
        auto listRow = area.removeFromTop (juce::jmin (96, juce::jmax (60, area.getHeight() / 3)));
        const int half = (listRow.getWidth() - met::rowGap) / 2;
        gridField.setBounds (listRow.removeFromLeft (half));
        listRow.removeFromLeft (met::rowGap);
        yacenteField.setBounds (listRow);

        area.removeFromTop (met::rowGap);
        auto policyRow = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (policyRow, {
            { &repeatField, 110 },
            { &durationPolicyField, 170 },
            { &durationSeedField, 170 } });

        area.removeFromTop (met::rowGap);
        auto eventSelectRow = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (eventSelectRow, {
            { &eventBox, 130 },
            { &addEventButton, 90 },
            { &editEventButton, 90 },
            { &deleteEventButton, 100 },
            { &realiseEventsButton, 175 } });

        area.removeFromTop (met::rowGap);
        auto eventFieldRow = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (eventFieldRow, {
            { &eventStartField, 110 },
            { &eventDurationField, 120 },
            { &eventPitchMode, 90 },
            { &eventPitchField, 90 },
            { &eventDynamicsField, 100 },
            { &eventArticulationField, 120 },
            { &eventFlagsField, 90 } });

        area.removeFromTop (met::rowGap);
        auto eventChordRow = area.removeFromTop (juce::jmin (76, juce::jmax (56, area.getHeight() / 3)));
        eventChordField.setBounds (eventChordRow.removeFromLeft (
            juce::jmin (220, eventChordRow.getWidth() / 3)));
        eventChordRow.removeFromLeft (met::rowGap);
        eventResult.setBounds (eventChordRow.removeFromTop (srf::workbenchCompactRow));

        area.removeFromTop (met::rowGap);
        auto materialRow = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (materialRow, {
            { &materialBox, 150 },
            { &assignButton, 140 },
            { &materialResult, 240 } });

        // A canvas only takes space when it has something to draw; an empty
        // tab leaves the text area the full height instead of a blank band.
        const bool haveRhythm = ! rhythmLanes.empty();
        const bool haveEvents = document != nullptr && document->hasDocument()
                                && ! document->composition().events.empty();

        if (haveRhythm)
        {
            area.removeFromTop (met::rowGap);
            rhythmCanvas = area.removeFromTop (juce::jmin (120, area.getHeight() / 3));
        }
        else
        {
            rhythmCanvas = {};
        }

        if (haveEvents)
        {
            area.removeFromTop (met::rowGap);
            eventsCanvas = area.removeFromTop (juce::jmin (120, area.getHeight() / 2));
        }
        else
        {
            eventsCanvas = {};
        }

        area.removeFromTop (met::rowGap);
        previewText.setBounds (area);
    }

    void GuerreroWorkbench::layoutVoices (juce::Rectangle<int> area)
    {
        auto top = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (top, {
            { &voiceBox, 160 },
            { &transformField, 230 },
            { &transformParamAField, 140 },
            { &transformParamBField, 140 },
            { &applyTransformButton, 140 },
            { &undoButton, 100 } });

        area.removeFromTop (met::sectionGap);
        auto seedRow = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (seedRow, {
            { &seedBox, 150 },
            { &voiceCountField, 150 },
            { &sendSeedButton, 170 } });

        area.removeFromTop (met::sectionGap);
#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
        layoutControlRow (area.removeFromTop (srf::workbenchEditorRow),
                          { { &gendynVoice, 160 }, { &assignGendyn, 160 }, { &clearGendyn, 160 } });
        area.removeFromTop (met::sectionGap);
#endif
        voiceResult.setBounds (area.removeFromTop (srf::workbenchCompactRow));
    }

    void GuerreroWorkbench::layoutMasses (juce::Rectangle<int> area)
    {
        auto top = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (top, {
            { &massBox, 150 },
            { &massStartField, 110 },
            { &massDurationField, 120 },
            { &massTimeScaleField, 130 },
            { &massPitchScaleField, 135 } });

        area.removeFromTop (met::rowGap);
        auto refRow = area.removeFromTop (juce::jmin (84, juce::jmax (58, area.getHeight() / 2)));
        massThreadsField.setBounds (refRow.removeFromLeft (
            juce::jmin (240, refRow.getWidth() / 2)));
        refRow.removeFromLeft (met::rowGap);
        applyMassButton.setBounds (refRow.removeFromTop (srf::workbenchEditorRow)
                                        .removeFromLeft (130));

        if (! massLines.empty())
        {
            area.removeFromTop (met::wideGap);
            massCanvas = area.removeFromTop (juce::jmin (150, area.getHeight() / 2));
            area.removeFromTop (met::rowGap);
        }
        else
        {
            massCanvas = {};
            area.removeFromTop (met::rowGap);
        }
        massResult.setBounds (area);
    }

    void GuerreroWorkbench::layoutForm (juce::Rectangle<int> area)
    {
        auto row = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (row, {
            { &formTotalField, 130 },
            { &planButton, 70 },
            { &planResult, 320 } });

        area.removeFromTop (met::rowGap);
        auto weightsRow = area.removeFromTop (juce::jmin (76, juce::jmax (54, area.getHeight() / 5)));
        formWeightsField.setBounds (weightsRow.removeFromLeft (
            juce::jmin (360, weightsRow.getWidth() / 2)));

        area.removeFromTop (met::rowGap);
        row = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (row, {
            { &sectionBox, 150 },
            { &sectionNameField, 150 },
            { &sectionStartField, 110 },
            { &sectionDurationField, 130 },
            { &applySectionButton, 130 } });

        area.removeFromTop (met::rowGap);
        auto massesRow = area.removeFromTop (juce::jmin (72, juce::jmax (54, area.getHeight() / 5)));
        sectionMassesField.setBounds (massesRow.removeFromLeft (
            juce::jmin (300, massesRow.getWidth() / 2)));
        massesRow.removeFromLeft (met::rowGap);
        sectionResult.setBounds (massesRow.removeFromTop (srf::workbenchCompactRow));

        area.removeFromTop (met::rowGap);
        auto scheduleButtons = area.removeFromTop (srf::workbenchEditorRow);
        layoutControlRow (scheduleButtons, {
            { &presetButton, 110 },
            { &validateScheduleButton, 140 },
            { &scheduleResult, 320 } });

        area.removeFromTop (met::rowGap);
        auto provenanceArea = area.removeFromBottom (juce::jmin (140, area.getHeight() / 3));
        auto exportRow = provenanceArea.removeFromTop (srf::workbenchEditorRow);
        exportProvenanceButton.setBounds (exportRow.removeFromLeft (130));
        provenanceArea.removeFromTop (met::inlineGap);
        provenanceView.setBounds (provenanceArea);

        area.removeFromTop (met::rowGap);
        scheduleTable.setBounds (area);
    }

    void GuerreroWorkbench::layoutLayers (juce::Rectangle<int> area)
    {
        auto top = area.removeFromTop (srf::workbenchSummaryRow);
        layersRefreshButton.setBounds (top.removeFromRight (100)
                                           .reduced (0, srf::workbenchInset));
        top.removeFromRight (met::rowGap);
        layersText.setBounds (top);
        area.removeFromTop (met::sectionGap);

        auto bottom = area.removeFromBottom (srf::workbenchEditorRow);
        clearSecondLayerButton.setBounds (bottom.removeFromLeft (150)
                                              .reduced (0, srf::workbenchLayerInsetY));
        bottom.removeFromLeft (met::rowGap);
        clearReductionsButton.setBounds (bottom.removeFromLeft (150)
                                             .reduced (0, srf::workbenchLayerInsetY));
        bottom.removeFromLeft (met::wideGap);
        layersResult.setBounds (bottom.removeFromTop (srf::workbenchLabelRow));
        area.removeFromBottom (met::inlineGap);

        auto left = area.removeFromLeft (area.getWidth() / 2);
        left.removeFromRight (met::rowGap);
        auto right = area;
        auto topLeft = left.removeFromTop (left.getHeight() / 2);
        auto bottomLeft = left;
        auto topRight = right.removeFromTop (right.getHeight() / 2);
        auto bottomRight = right;

        auto cell = [] (juce::Rectangle<int> bounds,
                        compositionlab::ui::LabTableField& table,
                        juce::TextButton& button)
        {
            button.setBounds (bounds.removeFromBottom (srf::workbenchCompactRow)
                                  .removeFromRight (120)
                                  .reduced (0, srf::workbenchLayerInsetY));
            bounds.removeFromBottom (met::inlineGap);
            table.setBounds (bounds);
        };
        cell (topLeft, metersTable, applyMetersButton);
        cell (bottomLeft, phrasesTable, applyPhrasesButton);
        cell (topRight, gridsTable, applyGridsButton);
        cell (bottomRight, segmentsTable, applySegmentsButton);
    }

    void GuerreroWorkbench::resized()
    {
        auto panel = getLocalBounds().reduced (srf::workbenchPanelMargin);
        panel.reduce (srf::workbenchPanelPadX, srf::workbenchPanelPadY);

        auto header = panel.removeFromTop (srf::workbenchHeaderRow);
        closeButton.setBounds (header.removeFromRight (srf::workbenchCloseButtonWidth)
                                   .reduced (0, srf::workbenchCloseInsetY));
        openInLabButton.setVisible (onOpenInLab != nullptr);
        if (onOpenInLab != nullptr)
            openInLabButton.setBounds (
                header.removeFromRight (srf::workbenchOpenInLabButtonWidth)
                    .reduced (0, srf::workbenchCloseInsetY));
        title.setBounds (header);

        auto row = panel.removeFromTop (srf::workbenchTabRow);
        const int tabWidth = juce::jmin (srf::workbenchTabWidth, row.getWidth() / kTabCount);
        for (auto& t : tabs)
            t.setBounds (row.removeFromLeft (tabWidth).reduced (srf::workbenchInset,
                                                                srf::workbenchInset));

        panel.removeFromTop (met::sectionGap);

        auto statusArea = panel.removeFromBottom (srf::workbenchStatusBlock);
        documentLine.setBounds (statusArea.removeFromTop (srf::workbenchStatusLine));
        projectionLine.setBounds (statusArea.removeFromTop (srf::workbenchStatusLine));
        autosaveLine.setBounds (statusArea);

        // The action bars: the projection row, then the document row beneath it
        // (nearest the status lines). Two rows, not one: eleven buttons on a
        // single 1024-wide line would clip "Project threads".
        auto documentRow = panel.removeFromBottom (srf::workbenchActionRow);
        auto projectionRow = panel.removeFromBottom (srf::workbenchActionRow);

        // The two rows share what is left of their own line, under their own
        // caps and inside the band the action buttons live in. A narrow
        // window makes the buttons narrower rather than clipping them: the
        // band is the design, not a promise.
        const int documentShare = documentRow.getWidth() / 7;
        const int documentWidth = documentShare < srf::workbenchActionWidthMin
                                    ? documentShare
                                    : juce::jmin (srf::workbenchActionWidthMax,
                                                  juce::jmin (srf::workbenchDocumentActionWidth,
                                                              documentShare));
        actionLoad.setBounds (documentRow.removeFromLeft (documentWidth)
                                  .reduced (srf::workbenchInset, srf::workbenchInset));
        actionSave.setBounds (documentRow.removeFromLeft (documentWidth)
                                   .reduced (srf::workbenchInset, srf::workbenchInset));
        actionImportStation.setBounds (documentRow.removeFromLeft (documentWidth).reduced (2, 0));
        actionUndo.setBounds (documentRow.removeFromLeft (documentWidth)
                                  .reduced (srf::workbenchInset, srf::workbenchInset));
        actionRedo.setBounds (documentRow.removeFromLeft (documentWidth)
                                  .reduced (srf::workbenchInset, srf::workbenchInset));
        actionFreeze.setBounds (documentRow.removeFromLeft (documentWidth)
                                    .reduced (srf::workbenchInset, srf::workbenchInset));
        actionAdopt.setBounds (documentRow.removeFromLeft (documentWidth)
                                   .reduced (srf::workbenchInset, srf::workbenchInset));

        const int projectionShare = projectionRow.getWidth() / 5;
        const int projectionWidth = projectionShare < srf::workbenchActionWidthMin
                                    ? projectionShare
                                    : juce::jmin (srf::workbenchActionWidthMax,
                                                  juce::jmin (srf::workbenchProjectionActionWidth,
                                                              projectionShare));
        actionThreads.setBounds (projectionRow.removeFromLeft (projectionWidth)
                                     .reduced (srf::workbenchInset, srf::workbenchInset));
        actionForm.setBounds (projectionRow.removeFromLeft (projectionWidth)
                                  .reduced (srf::workbenchInset, srf::workbenchInset));
        actionEvents.setBounds (projectionRow.removeFromLeft (projectionWidth)
                                    .reduced (srf::workbenchInset, srf::workbenchInset));
        actionRebake.setBounds (projectionRow.removeFromLeft (projectionWidth)
                                    .reduced (srf::workbenchInset, srf::workbenchInset));
        actionExport.setBounds (projectionRow.removeFromLeft (projectionWidth)
                                    .reduced (srf::workbenchInset, srf::workbenchInset));

        auto content = panel.reduced (srf::workbenchContentPad);

        const bool geometry = currentTab == 0;
        const bool rhythm = currentTab == 1;
        const bool voices = currentTab == 2;
        const bool masses = currentTab == 3;
        const bool form = currentTab == 4;
        const bool layers = currentTab == 5;

        curveBox.setVisible (geometry);
        knotsTable.setVisible (geometry);
        applyKnotsButton.setVisible (geometry);
        errorLabel.setVisible (geometry);
        addEnvButton.setVisible (geometry);
        addSeedButton.setVisible (geometry);
        addThreadButton.setVisible (geometry);
        deleteCurveButton.setVisible (geometry);

        threadBox.setVisible (rhythm);
        gridField.setVisible (rhythm);
        yacenteField.setVisible (rhythm);
        repeatField.setVisible (rhythm);
        durationPolicyField.setVisible (rhythm);
        durationSeedField.setVisible (rhythm);
        previewButton.setVisible (rhythm);
        previewText.setVisible (rhythm);
        eventBox.setVisible (rhythm);
        for (auto* field : { &eventStartField, &eventDurationField,
                             &eventPitchField, &eventDynamicsField,
                             &eventArticulationField, &eventFlagsField })
            field->setVisible (rhythm);
        eventPitchMode.setVisible (rhythm);
        eventChordField.setVisible (rhythm);
        addEventButton.setVisible (rhythm);
        editEventButton.setVisible (rhythm);
        deleteEventButton.setVisible (rhythm);
        realiseEventsButton.setVisible (rhythm);
        eventResult.setVisible (rhythm);
        materialBox.setVisible (rhythm);
        assignButton.setVisible (rhythm);
        materialResult.setVisible (rhythm);

        voiceBox.setVisible (voices);
#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
        gendynVoice.setVisible (voices);
        assignGendyn.setVisible (voices);
        clearGendyn.setVisible (voices);
#endif
        transformField.setVisible (voices);
        transformParamAField.setVisible (voices);
        transformParamBField.setVisible (voices);
        applyTransformButton.setVisible (voices);
        undoButton.setVisible (voices);
        voiceResult.setVisible (voices);
        seedBox.setVisible (voices);
        voiceCountField.setVisible (voices);
        sendSeedButton.setVisible (voices);

        massBox.setVisible (masses);
        for (auto* field : { &massStartField, &massDurationField,
                             &massTimeScaleField, &massPitchScaleField })
            field->setVisible (masses);
        massThreadsField.setVisible (masses);
        applyMassButton.setVisible (masses);
        massResult.setVisible (masses);

        sectionBox.setVisible (form);
        formTotalField.setVisible (form);
        formWeightsField.setVisible (form);
        planButton.setVisible (form);
        planResult.setVisible (form);
        sectionNameField.setVisible (form);
        sectionStartField.setVisible (form);
        sectionDurationField.setVisible (form);
        sectionMassesField.setVisible (form);
        applySectionButton.setVisible (form);
        sectionResult.setVisible (form);
        scheduleTable.setVisible (form);
        presetButton.setVisible (form);
        validateScheduleButton.setVisible (form);
        scheduleResult.setVisible (form);
        provenanceView.setVisible (form);
        exportProvenanceButton.setVisible (form);

        layersText.setVisible (layers);
        layersRefreshButton.setVisible (layers);
        metersTable.setVisible (layers);
        phrasesTable.setVisible (layers);
        gridsTable.setVisible (layers);
        segmentsTable.setVisible (layers);
        applyMetersButton.setVisible (layers);
        applyPhrasesButton.setVisible (layers);
        applyGridsButton.setVisible (layers);
        applySegmentsButton.setVisible (layers);
        clearSecondLayerButton.setVisible (layers);
        clearReductionsButton.setVisible (layers);
        layersResult.setVisible (layers);

        if (geometry) layoutGeometry (content);
        else if (rhythm) layoutRhythm (content);
        else if (voices) layoutVoices (content);
        else if (masses) layoutMasses (content);
        else if (form) layoutForm (content);
        else if (layers) layoutLayers (content);
        else placeholder.setBounds (content);

        // Hiding or showing a tab's controls and resizing/clearing its canvases
        // leaves stale pixels until something else repaints this component;
        // refresh its whole area so a tab switch is immediate.
        repaint();

        // P7: the caption-tooltip rule, the same one the shell runs. A
        // caption that does not fit its button is ellipsized, and the
        // tooltip carries the whole caption.
        captionTooltips.apply (*this);
    }

    bool GuerreroWorkbench::keyPressed (const juce::KeyPress& key)
    {
        if (key.getKeyCode() == juce::KeyPress::escapeKey && onClose != nullptr)
        {
            onClose();
            return true;
        }
        const auto mods = key.getModifiers();
        if (mods.isCommandDown() && ! mods.isAltDown())
        {
            // Editable children handle text undo first. Keys that reach the
            // workbench use its document actions, including host refresh.
            const auto code = key.getKeyCode();
            if (code == 'z' || code == 'Z')
                return triggerAction (mods.isShiftDown() ? 8 : 7);
            if (! mods.isShiftDown() && (code == 'y' || code == 'Y'))
                return triggerAction (8);
        }
        return false;
    }
}

#endif // GUERRERO_INTEGRATION
