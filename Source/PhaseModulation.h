#pragma once

//==============================================================================
// R5.10 (the review's R052, section 28): the phase modulation panel.
//
// The PM tab's arcs modulate the carrier's phase: the ops, the preset, the
// ratio, the index, the index's envelope, the feedback, and the preset files.
//
// The review asks for the phase modulation controls to be decomposed:
//
//   "| `buildPmControls()`                                      | PhaseModulationPanel |"
//   (section 28)
//
// This header is the panel's description: the controls it owns, the two
// operator counts, the six presets and the voice each one writes, and the
// three knobs' domains and start values.
//
// It holds no widget and no document. The app keeps its widgets (the material
// inspector already says which of them the PM tab shows, Source/
// MaterialInspector.h) and its commands (the preset's assignment, the ops'
// assignment, the preset files); it asks this header what they mean. Before,
// the preset's five rows were if-chains that wrote four locals, and the two
// op counts were "the id is 2 ? 4 : 2" at three call sites.
//
// The header is free of JUCE on purpose: the description is data, and the
// data can be checked without a window.

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace upic::phase_modulation
{
    /** A control of the phase modulation panel. */
    enum class Control
    {
        Ops,       // the operator count
        Preset,    // the preset library
        Ratio,     // the modulator's ratio
        Index,     // the modulation index
        IndexEnv,  // the envelope that shapes the index
        Feedback,  // the modulator's feedback
        Import,    // a preset file
        Export,    // a preset file
        count
    };

    /** Every control the panel owns. */
    inline const std::vector<Control>& allControls()
    {
        static const std::vector<Control> controls =
        {
            Control::Ops, Control::Preset, Control::Ratio, Control::Index,
            Control::IndexEnv, Control::Feedback, Control::Import, Control::Export
        };
        return controls;
    }

    //---------------------------------------------------------------------------
    // The voice: the three knobs' domains. The ratio and the index are
    // skewed low, so the small values (where the timbre changes most) get
    // most of the travel.
    constexpr double kRatioMin = 0.1;
    constexpr double kRatioMax = 32.0;
    constexpr double kRatioInterval = 0.01;
    constexpr double kRatioSkew = 0.4;
    constexpr double kDefaultRatio = 2.0;

    constexpr double kIndexMin = 0.0;
    constexpr double kIndexMax = 20.0;
    constexpr double kIndexInterval = 0.01;
    constexpr double kIndexSkew = 0.4;
    constexpr double kDefaultIndex = 1.5;

    constexpr double kFeedbackMin = 0.0;
    constexpr double kFeedbackMax = 1.0;
    constexpr double kFeedbackInterval = 0.001;
    constexpr double kFeedbackSkew = 0.4;
    constexpr double kDefaultFeedback = 0.0;

    struct VoiceSettings
    {
        int operators;
        double feedback;
        std::array<double, 4> ratios;
        std::array<double, 4> depths;
    };

    inline VoiceSettings voiceSettings (int operators, double feedback,
                                        double ratio, double ratio2, double ratio3,
                                        double index, double index2, double index3) noexcept
    {
        return {
            operators == 4 ? 4 : 2,
            std::clamp (feedback, kFeedbackMin, kFeedbackMax),
            {1.0, std::clamp (ratio, kRatioMin, kRatioMax),
                  std::clamp (ratio2, kRatioMin, kRatioMax),
                  std::clamp (ratio3, kRatioMin, kRatioMax)},
            {0.0, std::clamp (index, kIndexMin, kIndexMax),
                  std::clamp (index2, kIndexMin, kIndexMax),
                  std::clamp (index3, kIndexMin, kIndexMax)}
        };
    }

    struct VoiceState
    {
        std::array<double, 5> phase {};
        std::array<float, 5> previous {};
        std::array<double, 4> feedbackSample {};

        // Advance the serial chain in radians using the drawn voice's
        // float sine and phase conversion for both forms of playback.
        template <typename Waveform>
        float nextSample (const VoiceSettings& settings, double frequency, double inverseSampleRate,
                          float indexEnvelope, const Waveform* carrier) noexcept
        {
            constexpr double twoPi = 6.283185307179586476925286766559;
            const int top = settings.operators - 1;
            const double topPhase = phase[top] + twoPi * settings.feedback * feedbackSample[top];
            const float topOutput = std::sin ((float) topPhase);
            feedbackSample[top] = topOutput;
            phase[top] += twoPi * (frequency * settings.ratios[top]) * inverseSampleRate;

            float carry = topOutput;
            for (int k = top - 1; k >= 1; --k)
            {
                carry = std::sin ((float) (phase[k] + settings.depths[k + 1] * (double) indexEnvelope * carry));
                phase[k] += twoPi * (frequency * settings.ratios[k]) * inverseSampleRate;
            }

            const float carrierPhase = (float) (phase[0] + settings.depths[1] * (double) indexEnvelope * carry);
            const float turns = carrierPhase / (float) twoPi;
            const float phase01 = carrierPhase >= 0.0f ? turns - std::floor (turns) : 0.0f;
            const float output = carrier != nullptr ? carrier->valueAt (phase01) : std::sin (carrierPhase);

            phase[0] += twoPi * frequency * inverseSampleRate;
            for (int k = 0; k < settings.operators; ++k)
                while (phase[k] >= twoPi)
                    phase[k] -= twoPi;
            return output;
        }
    };

    struct ExtendedSettings
    {
        std::array<double, 5> ratios {};
        std::array<double, 5> depths {};
        double feedback = 0.0;
        int top = 1;
    };

    // Operator 0 is the carrier. Each modulator feeds a lower-numbered
    // destination so the graph can be evaluated in descending order.
    struct Routing
    {
        const char* name;
        std::array<int, 4> destination;
    };

    inline constexpr std::array<Routing, 6> routings {{
        { "Parallel", { 0, 0, 0, 0 } },
        { "Two stacks", { 0, 1, 0, 3 } },
        { "Three in series and one parallel", { 0, 1, 2, 0 } },
        { "Two into one and one parallel", { 0, 1, 1, 0 } },
        { "One into two stages", { 0, 0, 1, 2 } },
        { "Four in series", { 0, 1, 2, 3 } }
    }};

    inline const Routing* routingForId (int id) noexcept
    {
        return id > 0 && id <= (int) routings.size() ? &routings[(std::size_t) id - 1] : nullptr;
    }

    constexpr int kMatrixRoutingId = (int) routings.size() + 1;
    constexpr std::size_t kMatrixOperators = 5;

    struct Matrix
    {
        // Rows are sources; columns are destinations. Depth is in radians.
        std::array<std::array<float, kMatrixOperators>, kMatrixOperators> depth {};
        std::array<float, kMatrixOperators> output { 1, 0, 0, 0, 0 };
        std::array<float, kMatrixOperators> ratio { 1, 2, 2, 3, 5 };

        bool operator== (const Matrix& other) const noexcept
        {
            return depth == other.depth && output == other.output && ratio == other.ratio;
        }
    };

    template <typename Carrier>
    inline float nextMatrixSample (VoiceState& voice, const Matrix& matrix, double frequency,
                                   double invSampleRate, const std::array<float, 4>& envelopes,
                                   float outputScale, Carrier&& carrier)
    {
        constexpr double twoPi = 6.283185307179586476925286766559;
        const auto previous = voice.previous;
        float output = 0.0f;
        for (auto destination = kMatrixOperators; destination-- > 0;)
        {
            double phase = voice.phase[destination];
            for (std::size_t source = 0; source < kMatrixOperators; ++source)
            {
                // Forward links in evaluation order use this sample. All
                // other links, including self-feedback, use the previous one.
                const float modulator = source > destination ? voice.previous[source] : previous[source];
                phase += matrix.depth[source][destination] * modulator;
            }
            const float sample = destination == 0 ? carrier ((float) phase)
                                                  : std::sin ((float) phase) * envelopes[destination - 1];
            voice.previous[destination] = sample;
            output += matrix.output[destination] * sample;
            const double turns = voice.phase[destination] / twoPi
                               + std::min (0.49, frequency * matrix.ratio[destination] * invSampleRate);
            voice.phase[destination] = (turns - std::floor (turns)) * twoPi;
        }
        return output * outputScale;
    }

    inline float nextRoutedCarrierPhase (VoiceState& voice, const ExtendedSettings& settings,
                                         const Routing& routing, double frequency, double invSampleRate,
                                         const std::array<float, 4>& envelopes)
    {
        constexpr double twoPi = 6.283185307179586476925286766559;
        std::array<double, 5> modulation {};
        modulation[4] = twoPi * settings.feedback * voice.previous[4];
        for (std::size_t stage = 4; stage > 0; --stage)
        {
            const float value = std::sin ((float) (voice.phase[stage] + modulation[stage]));
            voice.previous[stage] = value;
            modulation[(std::size_t) routing.destination[stage - 1]] +=
                settings.depths[stage] * envelopes[stage - 1] * value;
        }

        const float carrier = (float) (voice.phase[0] + modulation[0]);
        for (std::size_t stage = 0; stage < voice.phase.size(); ++stage)
        {
            const double ratio = stage == 0 ? 1.0 : settings.ratios[stage];
            const double turns = voice.phase[stage] / twoPi
                               + std::min (0.49, frequency * ratio * invSampleRate);
            voice.phase[stage] = (turns - std::floor (turns)) * twoPi;
        }
        return carrier;
    }

    inline ExtendedSettings voiceSettings (int mode,
                                        const std::array<double, 4>& ratios,
                                        const std::array<double, 4>& depths,
                                        double feedback)
    {
        ExtendedSettings settings;
        for (std::size_t i = 0; i < ratios.size(); ++i)
        {
            settings.ratios[i + 1] = std::clamp (ratios[i], kRatioMin, kRatioMax);
            settings.depths[i + 1] = std::clamp (depths[i], kIndexMin, kIndexMax);
        }
        settings.feedback = std::clamp (feedback, kFeedbackMin, kFeedbackMax);
        if (mode == 4)
            settings.top = settings.depths[4] > 0.0 ? 4 : 3;
        return settings;
    }

    //---------------------------------------------------------------------------
    // The operator counts. The box's item ids are 1 and 2; the counts they
    // name are 2 and 4. The piece carries the count itself (2 or 4), so the
    // two rules have to agree.
    struct Ops
    {
        const char* name = "";
        int count = 2;
    };

    inline const std::vector<Ops>& opsCounts()
    {
        static const std::vector<Ops> counts =
        {
            { "2-op", 2 },
            { "4-op", 4 }
        };
        return counts;
    }

    /** The item id of an operator count. */
    inline int opsItemId (int count)
    {
        return count == 4 ? 2 : 1;
    }

    /** The operator count an item id names. */
    inline int opsCountForItemId (int itemId)
    {
        return itemId == 2 ? 4 : 2;
    }

    //---------------------------------------------------------------------------
    // The presets. The list's first item is manual - it writes nothing, it
    // only leaves the voice where the user put it. The five presets follow:
    // each one writes the ratio, the index, the index's envelope (an
    // envelope id, 0 being the flat amp envelope) and the feedback.
    constexpr int kManualItemId = 1;

    /** The name the manual item carries. */
    inline const char* manualName()
    {
        return "(manual)";
    }

    struct Preset
    {
        int itemId = 2;         // the dropdown's item id
        const char* name = "";
        double ratio = 2.0;
        double index = 1.5;
        int indexEnv = 0;       // the envelope's id
        double feedback = 0.0;
    };

    inline const std::vector<Preset>& presets()
    {
        static const std::vector<Preset> table =
        {
            { 2, "Bell (2.0x, percussive)",      2.0,   2.5, 1, 0.0 },
            { 3, "Brass (1.0x, flat)",           1.0,   1.0, 0, 0.1 },
            { 4, "Pluck (3.0x, percussive)",     3.0,   4.0, 1, 0.0 },
            { 5, "Organ (1.0x, sustain, fb)",    1.0,   0.5, 0, 0.3 },
            { 6, "Metallic (1.414x, perc, fb)",  1.414, 5.0, 1, 0.2 }
        };
        return table;
    }

    /** True when the item writes nothing (the manual item). */
    inline bool isManualItem (int itemId)
    {
        return itemId <= kManualItemId;
    }

    /** The preset an item id names, or nullptr for the manual item and for an
        id the list does not carry. */
    inline const Preset* presetForItemId (int itemId)
    {
        for (auto& preset : presets())
            if (preset.itemId == itemId) return &preset;
        return nullptr;
    }

    //---------------------------------------------------------------------------
    // The wording: the panel's controls have no tooltips of their own today,
    // so every control says nothing. The function stays so the suite can pin
    // the silence, and so a later note has one place to go.
    inline const char* tooltip (Control)
    {
        return "";
    }
}
