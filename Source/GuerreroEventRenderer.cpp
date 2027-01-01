#include "GuerreroEventRenderer.h"

#if GUERRERO_INTEGRATION

#include <algorithm>
#include <cmath>

namespace upic
{
#if defined(UPIC_GENDYN_DEVELOPMENT_LIBRARY)
std::unique_ptr<gendynbridge::GendynBackend> openDevelopmentGendynBackend()
{
    auto library = std::make_shared<juce::DynamicLibrary>();
    if (! library->open (juce::String::fromUTF8 (UPIC_GENDYN_DEVELOPMENT_LIBRARY)))
        return {};
    gendynbridge::CAbi api;
    api.version = reinterpret_cast<decltype (api.version)> (library->getFunction ("gendyn_c_version"));
    api.create = reinterpret_cast<decltype (api.create)> (library->getFunction ("gendyn_create"));
    api.destroy = reinterpret_cast<decltype (api.destroy)> (library->getFunction ("gendyn_destroy"));
    api.configure = reinterpret_cast<decltype (api.configure)> (library->getFunction ("gendyn_configure"));
    api.reset = reinterpret_cast<decltype (api.reset)> (library->getFunction ("gendyn_reset"));
    api.render = reinterpret_cast<decltype (api.render)> (library->getFunction ("gendyn_render_samples"));
    return gendynbridge::CAbiBackend::open (api, std::move (library));
}
#endif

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
    inverseSampleRate = 1.0 / sampleRate;

    // Prepare per-voice DSP on the message thread, including vocoder memory.
    for (auto& voice : voices)
    {
        voice.liveShifter.prepare (sampleRate);
        voice.gendyn = gendynBackend != nullptr ? gendynBackend->create (sampleRate)
                                                : nullptr;
    }

    const double attackSamples = std::max (1.0, kAttackSeconds * sampleRate);
    const double releaseSamples = std::max (1.0, kReleaseSeconds * sampleRate);
    attackStep = 1.0 / attackSamples;
    releaseStep = 1.0 / releaseSamples;

    reset();
}

void GuerreroEventRenderer::setGendynBackend (std::unique_ptr<gendynbridge::GendynBackend> backend)
{
    allNotesOff();
    gendynBackend = std::move (backend);

    for (auto& voice : voices)
        voice.gendyn = gendynBackend != nullptr ? gendynBackend->create (sampleRate)
                                                : nullptr;
}

bool GuerreroEventRenderer::hasGendynVoices() const noexcept
{
    return std::all_of (voices.begin(), voices.end(), [] (const auto& voice)
                        { return voice.gendyn != nullptr; });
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
    voice.indexEnvelope = nullptr;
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

    // The index envelope shapes the PM depths. Without one the amplitude
    // envelope does, as in the host engine.
    if (voice.pmIndexEnvId > 0)
        for (const auto& envelope : snapshot->envelopes)
            if (envelope.id == voice.pmIndexEnvId)
            {
                voice.indexEnvelope = &envelope;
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
    target->secondLayer = command.secondLayer;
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
    target->liveAnchored = false;
    if (material.mode == 2)
        target->liveRatio = std::clamp (std::clamp (command.frequencyHz, kMinFreq, kMaxFreq)
                                        / std::max (1.0, material.refFreq),
                                        kLiveMinRatio, kLiveMaxRatio);
    if (material.mode == 3)
    {
        target->pmVoice = {};
        target->pmSettings = phase_modulation::voiceSettings (
            material.pmOps, material.pmFeedback, material.pmRatio, material.pmR2, material.pmR3,
            material.pmIndex, material.pmI2, material.pmI3);
        target->pmFrequency = std::clamp (command.frequencyHz, kMinFreq, kMaxFreq);
    }
    target->pmIndexEnvId = material.pmIndexEnvId;
    target->indexEnvelope = nullptr;
    target->noteStart = command.sample;
    target->noteEnd = command.sample
                    + std::max<std::uint64_t> (command.durationSamples, 1);
    target->wave = nullptr;
    target->hostEnvelope = nullptr;
    resolveMaterial (*target, snapshot);

    // GENDYN: a fresh, deterministic walk per note and a direct retune.
    if (target->mode == 4 && target->gendyn != nullptr)
    {
        const std::uint32_t seed = (std::uint32_t) (command.eventId * 2654435761u)
                                 ^ (std::uint32_t) command.voiceId;
        target->gendyn->setFrequency (command.frequencyHz);
        target->gendyn->reset (seed);
    }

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
            && voice.secondLayer == command.secondLayer
            && voice.voiceId == command.voiceId)
            voice.releasing = true;
}

bool GuerreroEventRenderer::render (const GuerreroScheduleSnapshot* schedule,
                                    const ModelSnapshot* snapshot,
                                    bool playing,
                                    int numSamples,
                                    float* left,
                                    float* right,
                                    LiveInputView liveInput,
                                    LiveShifter::Mode liveMode,
                                    int liveGrainMs)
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

    // Re-index at the current composition position. The position is the
    // transport's, set by seek() on a page seek or advanced per sample while
    // playing; it is NOT reset to zero when a new schedule is published or a
    // fresh Play starts.
    auto reindexAtPosition = [&]
    {
        commandIndex = (std::size_t) (std::lower_bound (
            commands.begin(), commands.end(), position,
            [] (const GuerreroCommand& command, std::uint64_t sample)
            {
                return command.sample < sample;
            }) - commands.begin());
    };

    if (schedule->generation != seenGeneration)
    {
        seenGeneration = schedule->generation;
        reindexAtPosition();
        seekPending = false;
        allNotesOff();
    }
    else if (seekPending)
    {
        reindexAtPosition();
        seekPending = false;
        allNotesOff();
    }
    else if (! wasPlaying)
    {
        // Resume at the transport's position. The old rule restarted the
        // composition at beat zero on every Play, so a page seeked to 5 s
        // still played the beat-zero note; the composition now follows the
        // host playhead like the arcs do.
        reindexAtPosition();
        allNotesOff();
    }

    wasPlaying = true;

    // Resolve the host material once per block. A missing snapshot or id falls
    // back to the preview sine; the pointers stay valid while the snapshot is
    // live for this block.
    for (auto& voice : voices)
    {
        resolveMaterial (voice, snapshot);
        if (voice.active && voice.mode == 2)
            voice.liveShifter.setGrainMs (liveGrainMs);
    }

    bool produced = false;

    for (int i = 0; i < numSamples; ++i)
    {
        while (commandIndex < commands.size()
               && commands[commandIndex].sample <= position)
        {
            const auto& command = commands[commandIndex];
            if (command.kind == GuerreroCommandKind::NoteOn)
                noteOn (command, materialForVoice (*schedule, command.voiceId), snapshot);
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

            // The note's progress from 0 to 1. The host envelope and the
            // index envelope are both read at it.
            const double life = voice.noteEnd > voice.noteStart
                ? (double) (position - voice.noteStart)
                      / (double) (voice.noteEnd - voice.noteStart)
                : 1.0;
            const float clampedLife = (float) std::clamp (life, 0.0, 1.0);

            float hostEnvelope = 1.0f;
            if (voice.hostEnvelope != nullptr)
                hostEnvelope = voice.hostEnvelope->valueAt (clampedLife);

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
            else if (voice.mode == 2)
            {
                if (liveInput.available())
                {
                    const auto frame = liveInput.writeEnd - (numSamples - i);
                    if (! voice.liveAnchored || voice.liveMode != liveMode
                        || voice.liveReversed != liveInput.reversed)
                    {
                        voice.liveShifter.setMode (liveMode);
                        voice.liveShifter.setGrainMs (liveGrainMs);
                        voice.liveShifter.reset (frame);
                        voice.liveMode = liveMode;
                        voice.liveReversed = liveInput.reversed;
                        voice.liveAnchored = true;
                    }
                    oscillator = voice.liveShifter.next (liveInput.left, liveInput.right,
                                                         liveInput.size, frame, voice.liveRatio);
                }
                else
                    voice.liveAnchored = false;
            }
            else if (voice.mode == 4 && voice.gendyn != nullptr)
            {
                // GENDYN: the backend renders the sample; the host envelope and
                // gain still apply in the mix below.
                oscillator = voice.gendyn->nextSample();
            }
            else if (voice.mode == 3)
            {
                const auto* idxEnv = voice.pmIndexEnvId > 0 ? voice.indexEnvelope : voice.hostEnvelope;
                const float idxE = idxEnv != nullptr ? idxEnv->valueAt (clampedLife) : 1.0f;
                oscillator = voice.pmVoice.nextSample (voice.pmSettings, voice.pmFrequency,
                                                      inverseSampleRate, idxE, voice.wave);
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
