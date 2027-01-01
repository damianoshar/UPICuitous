#include "GuerreroDocument.h"

#if GUERRERO_INTEGRATION

#include "guerrero/core/CompositionIO.h"

#include "guerrero/generator/Generator.h"
#include "guerrero/geometry/Station3D.h"

#include "PickedFile.h"

#include <cstring>
#include <type_traits>
#include <variant>

namespace upic
{
    namespace
    {
        //======================================================================
        // P0.1g: the document's content hash.
        //
        // The identity of a document is its CONTENT, not its name and not its
        // revision number: an undo brings the earlier content back, and a
        // projection that matches that content is fresh again. The hash
        // covers every field of the composition, so a change anywhere changes
        // it - and the same content always gives the same hash.
        //
        // The doubles are hashed by their bits, so two documents that differ
        // in the last bit of a knot are two documents.
        //======================================================================
        struct ContentHash
        {
            std::uint64_t h = 1469598103934665603ULL;

            void byte (unsigned char b)
            {
                h ^= (std::uint64_t) b;
                h *= 1099511628211ULL;
            }

            void bytes (const void* data, std::size_t n)
            {
                const auto* p = (const unsigned char*) data;
                for (std::size_t i = 0; i < n; ++i)
                    byte (p[i]);
            }

            void integer (std::uint64_t v)
            {
                for (int i = 0; i < 8; ++i)
                    byte ((unsigned char) ((v >> (i * 8)) & 0xffu));
            }

            void signedInteger (std::int64_t v)
            {
                integer ((std::uint64_t) v);
            }

            void real (double v)
            {
                std::uint64_t bits = 0;
                std::memcpy (&bits, &v, sizeof (bits));
                integer (bits);
            }

            void boolean (bool v) { byte (v ? 1 : 0); }

            void text (const std::string& s)
            {
                integer ((std::uint64_t) s.size());
                bytes (s.data(), s.size());
            }

            void rational (const guerrero::RationalBeatTime& r)
            {
                signedInteger (r.numerator);
                signedInteger (r.denominator);
            }
        };

        void hashCurve (ContentHash& h, const guerrero::Curve& c)
        {
            h.integer (c.id);
            h.integer (c.parentId);
            h.integer (c.revision);
            h.integer ((std::uint64_t) c.knots.size());
            for (const auto& k : c.knots)
            {
                h.real (k.time);
                h.real (k.log2Hz);
                h.real (k.amplitude);
                h.integer (k.flags);
            }
            h.text (c.name);
            h.integer (c.generationVersion);
            h.text (c.generatorType);
            h.integer (c.seed);
        }

        void hashTransform (ContentHash& h, const guerrero::ThreadTransform& t)
        {
            // The variant's index first: two different operations may well
            // carry the same bytes.
            h.integer ((std::uint64_t) t.index());
            std::visit ([&h] (const auto& op)
            {
                using T = std::decay_t<decltype (op)>;
                if constexpr (std::is_same_v<T, guerrero::InvertPitchTransform>)
                {
                    h.real (op.centerLog2Hz);
                }
                else if constexpr (std::is_same_v<T, guerrero::RetrogradeTimeTransform>)
                {
                    h.byte (0);
                }
                else if constexpr (std::is_same_v<T, guerrero::CompressPitchTransform>)
                {
                    h.real (op.anchorLog2Hz);
                    h.real (op.scale);
                }
                else if constexpr (std::is_same_v<T, guerrero::ScaleTimeTransform>)
                {
                    h.real (op.anchorTime);
                    h.real (op.scale);
                }
                else if constexpr (std::is_same_v<T, guerrero::TransposeTransform>)
                {
                    h.signedInteger (op.semitones);
                }
            }, t);
        }

        void hashRhythmicProvenance (ContentHash& h, const guerrero::RhythmicProvenance& p)
        {
            h.integer (p.sequenceId);
            h.integer (p.sequenceIndex);
            h.integer (p.yacenteUnits);
            h.integer ((std::uint64_t) p.selectionPolicy);
            h.boolean (p.selectionSeed.has_value());
            if (p.selectionSeed.has_value()) h.integer (*p.selectionSeed);
            h.real (p.calibrationReferenceHz);
            h.signedInteger (p.calibrationReferenceQuarterTone);
            h.signedInteger (p.rangeMinimumQuarterTone);
            h.signedInteger (p.rangeMaximumQuarterTone);
            h.integer ((std::uint64_t) p.rangePolicy);
            h.integer ((std::uint64_t) p.components.size());
            for (const auto& c : p.components)
            {
                h.integer (c.measure);
                h.integer (c.beat);
                h.integer (c.subdivisionCount);
                h.integer (c.firstSubdivision);
                h.integer (c.unitCount);
            }
        }

        void hashEvent (ContentHash& h, const guerrero::MusicalEvent& e, bool legacy)
        {
            h.integer (e.id);
            h.integer (e.sourceCurveId);
            h.integer (e.voiceId);
            h.integer (e.materialId);
            h.rational (e.startTime);
            h.rational (e.duration);
            h.boolean (e.pitch.has_value());
            if (e.pitch.has_value())
                h.signedInteger ((std::int64_t) e.pitch->value);
            h.integer ((std::uint64_t) e.chord.size());
            for (const auto& chordPitch : e.chord)
                h.signedInteger ((std::int64_t) chordPitch.value);
            h.real (e.dynamics);
            if (! legacy && e.sustain.code())
            {
                h.text ("sustain");
                h.integer (e.sustain.code());
            }
            h.integer (e.articulation);
            h.integer (e.flags);
            h.boolean (e.rhythmicProvenance.has_value());
            if (e.rhythmicProvenance.has_value())
                hashRhythmicProvenance (h, *e.rhythmicProvenance);
            // Leave existing bindings unchanged for events with no extra notation.
            if (! legacy && (e.notationFlags || e.writtenArticulations || e.writtenTechnique || e.flavour))
            {
                h.text ("scoreNotation");
                h.byte (e.notationFlags);
                h.byte (e.writtenArticulations);
                h.byte (e.writtenTechnique);
                h.byte (e.flavour);
            }
        }

        std::uint64_t identityOf (const guerrero::Composition& c, bool legacy = false)
        {
            ContentHash h;

            h.text (c.name);
            h.integer (c.version);
            if (c.firstMeasureNumber != 1)
            {
                h.text ("firstMeasureNumber");
                h.integer (c.firstMeasureNumber);
            }
            if (! c.densityTargets.empty())
            {
                h.text ("densityTargets");
                h.integer ((std::uint64_t) c.densityTargets.size());
                for (const auto& [measure, count] : c.densityTargets)
                {
                    h.integer (measure);
                    h.integer (count);
                }
            }
            h.integer (c.seed);

            h.integer ((std::uint64_t) c.envelopes.size());
            for (const auto& e : c.envelopes)
                hashCurve (h, e);

            h.integer ((std::uint64_t) c.seeds.size());
            for (const auto& s : c.seeds)
            {
                hashCurve (h, s);
                h.integer (s.lowerEnvelopeId);
                h.integer (s.upperEnvelopeId);
            }

            h.integer ((std::uint64_t) c.threads.size());
            for (const auto& t : c.threads)
            {
                hashCurve (h, t);
                h.integer (t.sourceSeedId);
                h.integer (t.derivedFromThreadId);
                h.integer ((std::uint64_t) t.transformStack.size());
                for (const auto& s : t.transformStack)
                    h.text (s);
                h.integer ((std::uint64_t) t.transformOperations.size());
                for (const auto& op : t.transformOperations)
                    hashTransform (h, op);
                h.integer ((std::uint64_t) t.transformMode);
                h.integer (t.voiceId);
                h.integer (t.materialId);
                if (t.rhythmicMaterial.kind != guerrero::MaterialType::Counterpoint)
                {
                    h.text ("thread rhythmic material");
                    h.integer ((std::uint64_t) t.rhythmicMaterial.kind);
                    h.integer ((std::uint64_t) t.rhythmicMaterial.repeats);
                }
            }

            h.integer ((std::uint64_t) c.events.size());
            for (const auto& e : c.events)
                hashEvent (h, e, legacy);

            h.integer ((std::uint64_t) c.masses.size());
            for (const auto& m : c.masses)
            {
                h.integer (m.id);
                h.integer ((std::uint64_t) m.threadIds.size());
                for (const auto& id : m.threadIds)
                    h.integer (id);
                h.rational (m.startTime);
                h.rational (m.duration);
                h.integer (m.materialId);
                h.integer (m.textureId);
                h.real (m.timeScale);
                h.real (m.pitchScale);
            }

            h.integer ((std::uint64_t) c.sections.size());
            for (const auto& s : c.sections)
            {
                h.integer (s.id);
                h.text (s.name);
                h.rational (s.startTime);
                h.rational (s.duration);
                h.integer ((std::uint64_t) s.massIds.size());
                for (const auto& id : s.massIds)
                    h.integer (id);
                h.integer ((std::uint64_t) s.proportions.size());
                for (const auto& p : s.proportions)
                    h.real (p);
            }

            h.integer ((std::uint64_t) c.tempoMap.size());
            for (const auto& e : c.tempoMap)
            {
                h.rational (e.beatPosition);
                h.real (e.bpm);
            }

            h.integer ((std::uint64_t) c.meters.size());
            for (const auto& m : c.meters)
            {
                h.integer (m.measure);
                h.integer (m.numerator);
                h.integer (m.denominator);
            }

            h.integer ((std::uint64_t) c.phrases.size());
            for (const auto& p : c.phrases)
            {
                h.integer (p.id);
                h.integer ((std::uint64_t) p.kind);
                h.text (p.name);
                h.integer (p.startMeasure);
                h.integer (p.endMeasure);
            }

            h.integer ((std::uint64_t) c.segmentations.size());
            for (const auto& s : c.segmentations)
            {
                h.integer (s.id);
                h.text (s.name);
                h.rational (s.sourceStart);
                h.rational (s.sourceDuration);
                h.rational (s.destinationStart);
                h.rational (s.destinationDuration);
                h.integer (s.slotCount);
                h.integer ((std::uint64_t) s.relationship);
                h.integer ((std::uint64_t) s.sourceVoices.size());
                for (const auto voice : s.sourceVoices)
                    h.integer (voice);
                if (s.encapsulationSource)
                {
                    h.text ("encapsulation");
                    h.integer ((std::uint64_t) *s.encapsulationSource);
                }
            }

            h.integer ((std::uint64_t) c.secondLayer.size());
            for (const auto& e : c.secondLayer)
                hashEvent (h, e, legacy);

            h.integer ((std::uint64_t) c.rhythmGrids.size());
            for (const auto& g : c.rhythmGrids)
            {
                h.integer (g.voiceId);
                h.integer ((std::uint64_t) g.measures.size());
                for (const auto& m : g.measures)
                {
                    h.integer (m.measure);
                    h.integer ((std::uint64_t) m.subdivisions.size());
                    for (const auto s : m.subdivisions)
                        h.integer (s);
                }
            }

            h.integer ((std::uint64_t) c.reductions.size());
            for (const auto& r : c.reductions)
            {
                h.integer (r.id);
                h.text (r.name);
                h.integer ((std::uint64_t) r.kind);
                h.integer (r.sourceEvents);
                h.integer (r.resultEvents);
                h.integer (r.targetVoices);
                h.real (r.factor);
                h.rational (r.destinationStart);
                h.rational (r.destinationDuration);
                h.integer ((std::uint64_t) r.voices.size());
                for (const auto voice : r.voices)
                    h.integer (voice);
                h.integer ((std::uint64_t) r.materials.size());
                for (const auto material : r.materials)
                    h.integer (material);
                h.integer (r.selectionStart.has_value() ? 1 : 0);
                if (r.selectionStart.has_value()
                    && r.selectionEnd.has_value())
                {
                    h.rational (*r.selectionStart);
                    h.rational (*r.selectionEnd);
                }
                h.integer (r.outputHash);
                if (! r.affectedEvents.empty())
                {
                    h.text ("affectedEvents");
                    h.integer ((std::uint64_t) r.affectedEvents.size());
                    for (const auto id : r.affectedEvents)
                        h.integer (id);
                }
            }

            h.integer ((std::uint64_t) c.modulations.size());
            for (const auto& m : c.modulations)
            {
                h.integer (m.id);
                h.text (m.name);
                h.text (m.operation);
                h.integer (m.sourceEvents);
                h.integer (m.changedEvents);
                h.integer (m.resultEvents);
                h.signedInteger (m.amount);
                h.real (m.scale);
                h.integer (m.material);
                h.integer ((std::uint64_t) m.voices.size());
                for (const auto voice : m.voices)
                    h.integer (voice);
                h.integer ((std::uint64_t) m.materials.size());
                for (const auto material : m.materials)
                    h.integer (material);
                h.integer ((std::uint64_t) m.palette.size());
                for (const auto material : m.palette)
                    h.integer (material);
                h.integer (m.seed);
                h.signedInteger (m.resampleSteps);
                h.text (m.splineKind);
                h.real (m.tension);
                h.integer (m.outputHash);
                if (! m.affectedEvents.empty())
                {
                    h.text ("affectedEvents");
                    h.integer ((std::uint64_t) m.affectedEvents.size());
                    for (const auto id : m.affectedEvents)
                        h.integer (id);
                }
                if (! m.detachedRhythmicSequences.empty())
                {
                    h.text ("detachedRhythmicSequences");
                    h.integer ((std::uint64_t) m.detachedRhythmicSequences.size());
                    for (const auto id : m.detachedRhythmicSequences)
                        h.integer (id);
                }
                if (m.replayInput)
                {
                    const auto& input = *m.replayInput;
                    h.text ("modulationReplayInput");
                    h.integer (input.eventHash);
                    h.integer (input.selectedEvents);
                    h.integer (input.clampDynamics);
                    h.integer (input.startBeat.has_value());
                    if (input.startBeat)
                        h.rational (*input.startBeat);
                    h.integer (input.endBeat.has_value());
                    if (input.endBeat)
                        h.rational (*input.endBeat);
                }
            }

            if (! c.voiceInstruments.empty())
            {
                h.text ("voiceInstruments");
                h.integer ((std::uint64_t) c.voiceInstruments.size());
                for (const auto& [voice, instrument] : c.voiceInstruments)
                {
                    h.integer ((std::uint64_t) voice);
                    h.integer ((std::uint64_t) instrument);
                }
            }

            if (! c.instrumentColours.empty())
            {
                h.text ("instrumentColours");
                h.integer ((std::uint64_t) c.instrumentColours.size());
                for (const auto& [instrument, rgb] : c.instrumentColours)
                {
                    h.integer ((std::uint64_t) instrument);
                    h.integer ((std::uint64_t) rgb);
                }
            }

            if (c.stationWorkspace)
            {
                const auto& station = *c.stationWorkspace;
                auto point = [&h] (const guerrero::geometry::Point3& p)
                {
                    h.real (p.x);
                    h.real (p.y);
                    h.real (p.z);
                };
                auto bound = [&h] (const std::optional<double>& value)
                {
                    h.integer (value.has_value());
                    if (value)
                        h.real (*value);
                };
                h.text ("stationWorkspace");
                h.integer ((std::uint64_t) station.source.points.size());
                for (const auto& source : station.source.points)
                {
                    point (source.position);
                    h.integer (source.voiceId);
                    h.integer (source.materialId);
                    h.rational (source.duration.canonical());
                    h.integer (source.sourceId);
                    if (! legacy && source.sourcePolyphony != 1)
                    {
                        h.text ("sourcePolyphony");
                        h.integer (source.sourcePolyphony);
                    }
                }
                point (station.rotationDegrees);
                point (station.translation);
                h.real (station.scale);
                const auto& filter = station.filter;
                h.integer ((std::uint64_t) filter.voices.size());
                for (const auto voice : filter.voices)
                    h.integer (voice);
                h.integer ((std::uint64_t) filter.materials.size());
                for (const auto material : filter.materials)
                    h.integer (material);
                h.integer (filter.colour.has_value());
                if (filter.colour)
                    h.integer (*filter.colour);
                bound (filter.zone.minX);
                bound (filter.zone.maxX);
                bound (filter.zone.minY);
                bound (filter.zone.maxY);
                bound (filter.zone.minZ);
                bound (filter.zone.maxZ);
                const auto& projection = station.projection;
                h.real (projection.minBeat);
                h.real (projection.maxBeat);
                h.signedInteger (projection.minPitch);
                h.signedInteger (projection.maxPitch);
                h.integer (projection.compressOutOfRange);
                h.integer (projection.scaleDurations);
                if (! legacy && (projection.joinCoincidentPitches || projection.onsetGridTicks != 1
                    || projection.perspective != 0.0 || projection.oneTickDurations
                    || projection.pitchReading != guerrero::station::PitchReading::Spatial
                    || projection.preserveTime || projection.splitVoices))
                {
                    h.text ("stationReading");
                    h.boolean (projection.joinCoincidentPitches);
                    h.integer (projection.onsetGridTicks);
                    h.real (projection.perspective);
                    h.boolean (projection.oneTickDurations);
                    h.integer (static_cast<std::uint32_t> (projection.pitchReading));
                    h.boolean (projection.preserveTime);
                    h.boolean (projection.splitVoices);
                }
            }
            if (! c.stationImports.empty())
            {
                h.text ("stationImports");
                h.integer ((std::uint64_t) c.stationImports.size());
                for (const auto& imported : c.stationImports)
                {
                    h.text (imported.sourceFile);
                    h.integer ((std::uint64_t) imported.eventSources.size());
                    for (const auto& event : imported.eventSources)
                    {
                        h.integer (event.first);
                        h.integer (event.second);
                    }
                }
            }

            if (! c.generatorPassages.empty())
            {
                h.text ("generatorPassages");
                h.integer ((std::uint64_t) c.generatorPassages.size());
                for (const auto& passage : c.generatorPassages)
                {
                    h.integer (guerrero::generator::hashRecipe (passage.recipe));
                    h.integer (passage.recipeHash);
                    h.integer (passage.recipe.outputHash);
                    h.integer (passage.eventHash);
                    h.integer (passage.firstEventId);
                    h.integer (passage.eventCount);
                    h.rational (passage.startBeat);
                    h.rational (passage.endBeat);
                    h.integer (passage.materialOverride ? (std::uint64_t) *passage.materialOverride + 1 : 0);
                    if (! passage.timingPlacements.empty())
                    {
                        h.text ("timingPlacements");
                        h.integer ((std::uint64_t) passage.timingPlacements.size());
                        for (const auto& timing : passage.timingPlacements)
                        {
                            h.integer (timing.eventIndex);
                            h.rational (timing.start);
                            h.rational (timing.duration);
                        }
                    }
                }
            }

            // Zero means "the identity could not be computed", so a hash of
            // zero is moved out of the way.
            return h.h != 0 ? h.h : 1u;
        }
    }

    std::uint64_t GuerreroDocument::legacyAttachmentIdentity() const
    {
        return loaded ? identityOf (document, true) : 0;
    }

    void GuerreroDocument::setComposition (guerrero::Composition value,
                                           const std::string& label)
    {
        commit (std::move (value), label);
    }

    bool GuerreroDocument::editComposition (
        const std::function<bool (guerrero::Composition&, std::string&)>& edit,
        std::string& error,
        const std::string& label)
    {
        if (! loaded)
        {
            error = "no document";
            return false;
        }

        // Work on a copy: a refused edit must leave everything untouched.
        guerrero::Composition candidate = document;
        if (! edit (candidate, error))
            return false;

        if (! candidate.validate())
        {
            const auto errors = candidate.getValidationErrors();
            error = errors.empty() ? "the edited composition is not valid"
                                   : errors.front();
            return false;
        }

        commit (std::move (candidate), label);
        error.clear();
        return true;
    }

    bool GuerreroDocument::commitEdited (const std::string& label,
                                         std::string& error)
    {
        if (! loaded)
        {
            error = "no document";
            return false;
        }

        if (! document.validate())
        {
            const auto errors = document.getValidationErrors();
            error = errors.empty() ? "the edited composition is not valid"
                                   : errors.front();
            // A panel changed the document in place before asking to commit:
            // put the last committed state back so a refused edit changes
            // nothing.
            if (! history.empty() && historyIndex < history.size())
                document = history[historyIndex].composition;
            return false;
        }

        commit (std::move (document), label);
        error.clear();
        return true;
    }

    void GuerreroDocument::clear() noexcept
    {
        document = {};
        loaded = false;
        history.clear();
        historyIndex = 0;
        currentRevision = 0;
        currentIdentity = 0;
    }

    void GuerreroDocument::commit (guerrero::Composition value,
                                   const std::string& label)
    {
        // A new commit after an undo discards the redo branch.
        if (historyIndex + 1 < history.size())
            history.resize (historyIndex + 1);

        document = std::move (value);
        loaded = true;
        ++currentRevision;
        // P0.1g: the identity of the new content. It is what tells a fresh
        // projection from a stale one.
        currentIdentity = identityOf (document);

        // The first commit starts the history with itself: creating or loading
        // a document is not an undo step back to an empty, unloaded document.
        history.push_back ({ document, currentRevision, currentIdentity, loaded, label });
        historyIndex = history.size() - 1;

        if (history.size() > kMaxHistory)
        {
            const std::size_t excess = history.size() - kMaxHistory;
            history.erase (history.begin(), history.begin() + (std::ptrdiff_t) excess);
            historyIndex = historyIndex >= excess ? historyIndex - excess : 0;
        }
    }

    bool GuerreroDocument::undo()
    {
        std::string label;
        return undo (label);
    }

    bool GuerreroDocument::undo (std::string& label)
    {
        if (historyIndex == 0)
            return false;

        label = history[historyIndex].label;
        --historyIndex;
        const auto& entry = history[historyIndex];
        document = entry.composition;
        loaded = entry.loaded;
        currentRevision = entry.revision;
        currentIdentity = entry.identity;
        return true;
    }

    bool GuerreroDocument::redo()
    {
        std::string label;
        return redo (label);
    }

    bool GuerreroDocument::redo (std::string& label)
    {
        if (history.empty() || historyIndex + 1 >= history.size())
            return false;

        ++historyIndex;
        const auto& entry = history[historyIndex];
        document = entry.composition;
        loaded = entry.loaded;
        currentRevision = entry.revision;
        currentIdentity = entry.identity;
        label = entry.label;
        return true;
    }

    std::string GuerreroDocument::nextUndoLabel() const
    {
        return canUndo() ? history[historyIndex].label : std::string();
    }

    std::string GuerreroDocument::nextRedoLabel() const
    {
        return canRedo() ? history[historyIndex + 1].label : std::string();
    }

    bool GuerreroDocument::loadFromText (const juce::String& text,
                                         juce::String& error,
                                         const std::string& label)
    {
        const auto result = guerrero::loadComposition (text.toStdString());
        if (! result.success)
        {
            error = juce::String (result.error);
            return false;
        }

        commit (result.composition, label);
        error.clear();
        return true;
    }

    bool GuerreroDocument::saveToText (juce::String& text, juce::String& error) const
    {
        text.clear();

        if (! loaded)
        {
            error = "There is no Guerrero composition to save";
            return false;
        }

        const auto result = guerrero::saveComposition (document);
        if (! result.success)
        {
            error = juce::String (result.error);
            return false;
        }

        text = juce::String::fromUTF8 (result.text.c_str(), (int) result.text.size());
        error.clear();
        return true;
    }

    bool GuerreroDocument::loadFromURL (const juce::URL& url, juce::String& error,
                                        const std::string& label)
    {
        PickedFile picked;
        if (! readPickedFile (url, picked,
                              (juce::int64) guerrero::kMaxCompositionDocumentBytes,
                              error))
            return false;

        const auto text = picked.file.loadFileAsString();
        picked.release();
        return loadFromText (text, error, label);
    }

    bool GuerreroDocument::saveToURL (const juce::URL& url, juce::String& error) const
    {
        juce::String text;
        if (! saveToText (text, error))
            return false;

        return writePickedBytes (url, text.toRawUTF8(),
                                 (size_t) text.getNumBytesAsUTF8(), error);
    }
}

#endif // GUERRERO_INTEGRATION
