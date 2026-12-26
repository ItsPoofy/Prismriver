#pragma once
#include <algorithm>
#include <cstdint>
#include <cstdlib>

namespace TouhouCtr::EffectMixer
{
constexpr unsigned RampFrames = 32;
struct Effect
{
    const int16_t *pcm = nullptr;
    unsigned frames = 0, channels = 0;
    int left = 0, right = 0;
};

// Keep quiet effects linear and round off peaks when voices overlap.
inline int16_t LimitPeak(int sample)
{
    constexpr int knee = 24576;
    constexpr int range = 32768 - knee;
    const int magnitude = std::abs(sample);
    if (magnitude <= knee)
        return int16_t(sample);

    const int excess = magnitude - knee;
    const int limited = 32768 - range * range / (range + excess);
    return int16_t(sample < 0 ? -limited : limited);
}

inline int Sample(const Effect &effect, unsigned frame, unsigned channel)
{
    return frame < effect.frames ? effect.pcm[frame * effect.channels + channel] : 0;
}
template<class Voice>
inline void MixVoice(const Effect &effect, Voice &voice, unsigned count, int32_t *mixed)
{
    const unsigned length = std::min(count, effect.frames - voice.position);
    const unsigned rampFrames = std::min(length, voice.ramp);
    for (unsigned frame = 0; frame < rampFrames; frame++)
    {
        int left = Sample(effect, voice.position, 0);
        int right = effect.channels == 1 ? left : Sample(effect, voice.position, 1);
        const int oldLeft = Sample(effect, voice.tail, 0);
        const int oldRight = effect.channels == 1 ? oldLeft : Sample(effect, voice.tail, 1);
        left = (left * int(RampFrames - voice.ramp) + oldLeft * int(voice.ramp)) / int(RampFrames);
        right = (right * int(RampFrames - voice.ramp) + oldRight * int(voice.ramp)) / int(RampFrames);
        ++voice.tail;
        --voice.ramp;
        mixed[frame * 2] += (left * effect.left) >> 15;
        mixed[frame * 2 + 1] += (right * effect.right) >> 15;
        ++voice.position;
    }
    // The remaining range is inside this sample and has no restart crossfade.
    const int16_t *pcm = effect.pcm + voice.position * effect.channels;
    if (effect.channels == 1)
    {
        for (unsigned frame = rampFrames; frame < length; frame++)
        {
            const int value = *pcm++;
            mixed[frame * 2] += (value * effect.left) >> 15;
            mixed[frame * 2 + 1] += (value * effect.right) >> 15;
        }
    }
    else
    {
        for (unsigned frame = rampFrames; frame < length; frame++)
        {
            mixed[frame * 2] += (int(pcm[0]) * effect.left) >> 15;
            mixed[frame * 2 + 1] += (int(pcm[1]) * effect.right) >> 15;
            pcm += 2;
        }
    }
    voice.position += length - rampFrames;
}
}
