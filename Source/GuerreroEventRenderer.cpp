#include "GuerreroEventRenderer.h"

#if GUERRERO_INTEGRATION

#include <algorithm>
#include <cmath>

namespace upic
{
namespace
{
    constexpr double kTwoPi = 6.283185307179586476925286766559;
    constexpr double kAttackSeconds = 0.005;
    constexpr double kReleaseSeconds = 0.010;
    constexpr float kVoiceGain = 0.2f;

    const GuerreroHostMaterial& materialForVoice (
        const GuerreroScheduleSnapshot& schedule, std::int64_t voiceId)
    {
        for (const auto& entry : schedule.voiceMaterials)
            if (entry.voiceId == voiceId)
                return entry.material;

        return schedule.material;
    }

    float sampleValue (const upic::SampleSlot& slot, int index)
    {
        if (! slot.loaded())
            return 0.0f;

        const int start = slot.regionStart();
        const int end = slot.regionEnd();
        const int frames = end - start;
        if (frames <= 0)
            return 0.0f;

        int wrapped = start + ((index - start) % frames + frames) % frames;
        const auto& buffer = *slot.data;

        if (buffer.getNumChannels() >= 2)
            return 0.5f * (buffer.getSample (0, wrapped)
                         + buffer.getSample (1, wrapped));

        return buffer.getSample (0, wrapped);
    }
}

void GuerreroEventRenderer::prepare (double rate)
{
    sampleRate = (rate > 0.0 && std::isfinite (rate)) ? rate : 44100.0;

    const double attackSamples = std::max (1.0, kAttackSeconds * sampleRate);
    const double releaseSamples = std::max (1.0, kReleaseSeconds * sampleRate);
    attackStep = 1.0 / attackSamples;
    releaseStep = 1.0 / releaseSamples;

    reset();
}

void GuerreroEventRenderer::reset()
{
    allNotesOff();
    position = 0;
    commandIndex = 0;
    seekPending = false;
    seenGeneration = 0;
    voiceOrder = 0;
    wasPlaying = false;
}

void GuerreroEventRenderer::seek (double seconds)
{
    const long double raw = (long double) seconds * sampleRate;
    position = raw > 0.0L ? (std::uint64_t) std::llround (raw) : 0;
    commandIndex = 0;
    seekPending = true;
    allNotesOff();
}

void GuerreroEventRenderer::allNotesOff()
{
    for (auto& voice : voices)
        voice.active = false;
}

void GuerreroEventRenderer::resolveMaterial (Voice& voice, const ModelSnapshot* snapshot)
{
    voice.wave = nullptr;
    voice.hostEnvelope = nullptr;
    voice.sample = nullptr;

    if (! voice.active || snapshot == nullptr)
        return;

    for (const auto& wave : snapshot->waveforms)
        if (wave.id == voice.waveformId)
        {
            voice.wave = &wave;
            break;
        }

    for (const auto& envelope : snapshot->envelopes)
        if (envelope.id == voice.envelopeId)
        {
            voice.hostEnvelope = &envelope;
            break;
        }

    for (const auto& slot : snapshot->slots)
        if (slot.id == voice.sampleId && slot.loaded())
        {
            voice.sample = &slot;
            break;
        }
}

void GuerreroEventRenderer::noteOn (const GuerreroCommand& command,
                                    const GuerreroHostMaterial& material,
                                    const ModelSnapshot* snapshot)
{
    if (! (command.frequencyHz > 0.0) || ! std::isfinite (command.frequencyHz))
        return;

    Voice* target = nullptr;
    for (auto& voice : voices)
    {
        if (! voice.active)
        {
            target = &voice;
            break;
        }
    }

    if (target == nullptr)
    {
        // Steal the oldest voice. The pool is fixed so the audio thread never
        // allocates when a dense section exceeds it.
        for (auto& voice : voices)
            if (target == nullptr || voice.startOrder < target->startOrder)
                target = &voice;
    }

    if (target == nullptr)
        return;

    target->active = true;
    target->releasing = false;
    target->phase01 = 0.0;
    target->increment = command.frequencyHz / sampleRate;
    target->gain = kVoiceGain * std::clamp (command.velocity, 0.0f, 1.0f);
    target->envelope = 0.0f;
    target->eventId = command.eventId;
    target->voiceId = command.voiceId;
    target->startOrder = ++voiceOrder;
    target->waveformId = material.waveformId;
    target->envelopeId = material.envelopeId;
    target->mode = material.mode;
    target->sampleId = material.sampleId;
    target->sample = nullptr;
    target->samplePos = 0.0;
    target->sampleIncrement = 1.0;
    target->sampleReverse = false;
    target->pmRatio = material.pmRatio;
    target->pmIndex = material.pmIndex;
    target->pmFeedback = material.pmFeedback;
    target->pmOps = material.pmOps;
    target->carrierPhase = 0.0;
    target->modPhase = 0.0;
    target->previousMod = 0.0;
    target->noteStart = command.sample;
    target->noteEnd = command.sample
                    + std::max<std::uint64_t> (command.durationSamples, 1);
    target->wave = nullptr;
    target->hostEnvelope = nullptr;
    resolveMaterial (*target, snapshot);

    if (target->mode == 1 && target->sample != nullptr)
    {
        const auto& slot = *target->sample;
        const double ref = slot.refFreq > 0.0
            ? slot.refFreq
            : (material.refFreq > 0.0 ? material.refFreq : 440.0);

        target->sampleIncrement = (command.frequencyHz / ref)
                                * (slot.sampleRate / sampleRate);
        target->sampleReverse = slot.reversed;
        target->samplePos = slot.reversed
            ? (double) (slot.regionEnd() - 1)
            : (double) slot.regionStart();
        target->gain *= juce::jlimit (0.0f, 2.0f, slot.level)
                      * juce::jlimit (0.0f, 2.0f, slot.gain);
    }
}

void GuerreroEventRenderer::noteOff (const GuerreroCommand& command)
{
    for (auto& voice : voices)
        if (voice.active
            && voice.eventId == command.eventId
            && voice.voiceId == command.voiceId)
            voice.releasing = true;
}

bool GuerreroEventRenderer::render (const GuerreroScheduleSnapshot* schedule,
                                    const ModelSnapshot* snapshot,
                                    bool playing,
                                    int numSamples,
                                    float* left,
                                    float* right)
{
    if (! playing)
    {
        if (wasPlaying)
            allNotesOff();
        wasPlaying = false;
        return false;
    }

    if (schedule == nullptr)
    {
        if (wasPlaying)
            allNotesOff();
        wasPlaying = false;
        return false;
    }

    const auto& commands = schedule->commands;

    if (schedule->generation != seenGeneration)
    {
        seenGeneration = schedule->generation;
        commandIndex = 0;
        position = 0;
        seekPending = false;
        allNotesOff();
    }
    else if (seekPending)
    {
        commandIndex = (std::size_t) (std::lower_bound (
            commands.begin(), commands.end(), position,
            [] (const GuerreroCommand& command, std::uint64_t sample)
            {
                return command.sample < sample;
            }) - commands.begin());
        seekPending = false;
        allNotesOff();
    }
    else if (! wasPlaying)
    {
        // A fresh Play starts the composition at its beat zero.
        commandIndex = 0;
        position = 0;
        allNotesOff();
    }

    wasPlaying = true;

    // Resolve the host material once per block. A missing snapshot or id falls
    // back to the preview sine; the pointers stay valid while the snapshot is
    // live for this block.
    for (auto& voice : voices)
        resolveMaterial (voice, snapshot);

    bool produced = false;

    for (int i = 0; i < numSamples; ++i)
    {
        while (commandIndex < commands.size()
               && commands[commandIndex].sample <= position)
        {
            const auto& command = commands[commandIndex];
            if (command.kind == GuerreroCommandKind::NoteOn)
                noteOn (command, materialForVoice (*schedule, command.voiceId),
                        snapshot);
            else
                noteOff (command);
            ++commandIndex;
        }

        float mix = 0.0f;

        for (auto& voice : voices)
        {
            if (! voice.active)
                continue;

            if (voice.releasing)
            {
                voice.envelope -= (float) releaseStep;
                if (voice.envelope <= 0.0f)
                {
                    voice.active = false;
                    continue;
                }
            }
            else if (voice.envelope < 1.0f)
            {
                voice.envelope += (float) attackStep;
                if (voice.envelope > 1.0f)
                    voice.envelope = 1.0f;
            }

            float oscillator = 0.0f;
            const bool sampleVoice = voice.mode == 1 && voice.sample != nullptr;

            if (sampleVoice)
            {
                const auto& slot = *voice.sample;
                const int start = slot.regionStart();
                const int end = slot.regionEnd();
                const int frames = end - start;

                if (frames > 0)
                {
                    const double pos = voice.samplePos;
                    const int index = (int) std::floor (pos);
                    const float fraction = (float) (pos - (double) index);
                    const float first = sampleValue (slot, index);
                    const float second = sampleValue (slot, index + 1);
                    oscillator = first + (second - first) * fraction;

                    double next = pos + (voice.sampleReverse
                                             ? -voice.sampleIncrement
                                             : voice.sampleIncrement);
                    while (next >= (double) end) next -= (double) frames;
                    while (next < (double) start) next += (double) frames;
                    voice.samplePos = next;
                }
            }
            else if (voice.mode == 3)
            {
                // 2-operator PM: the host's 4-operator chain is approximated by
                // its first modulator/carrier pair for event notes.
                voice.modPhase += voice.increment * voice.pmRatio;
                if (voice.modPhase >= 1.0)
                    voice.modPhase -= std::floor (voice.modPhase);

                const double mod = std::sin (voice.modPhase * kTwoPi)
                                 + voice.pmFeedback * voice.previousMod;
                voice.previousMod = mod;

                voice.carrierPhase += voice.increment;
                if (voice.carrierPhase >= 1.0)
                    voice.carrierPhase -= std::floor (voice.carrierPhase);

                const double phase = voice.carrierPhase + voice.pmIndex * mod;
                oscillator = voice.wave != nullptr
                    ? voice.wave->valueAt (phase)
                    : (float) std::sin (phase * kTwoPi);
            }
            else
            {
                oscillator = (voice.mode == 0 && voice.wave != nullptr)
                    ? voice.wave->valueAt (voice.phase01)
                    : (float) std::sin (voice.phase01 * kTwoPi);

                voice.phase01 += voice.increment;
                if (voice.phase01 >= 1.0)
                    voice.phase01 -= std::floor (voice.phase01);
            }

            float hostEnvelope = 1.0f;
            if (voice.hostEnvelope != nullptr)
            {
                const double life = voice.noteEnd > voice.noteStart
                    ? (double) (position - voice.noteStart)
                          / (double) (voice.noteEnd - voice.noteStart)
                    : 1.0;
                hostEnvelope = voice.hostEnvelope->valueAt (
                    (float) std::clamp (life, 0.0, 1.0));
            }

            mix += oscillator * voice.envelope * hostEnvelope * voice.gain;
        }

        if (std::abs (mix) > 1.0e-9f)
            produced = true;

        left[i] += mix;
        if (right != nullptr)
            right[i] += mix;

        ++position;
    }

    return produced;
}

} // namespace upic

#endif // GUERRERO_INTEGRATION
