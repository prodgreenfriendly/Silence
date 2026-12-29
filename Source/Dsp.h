#pragma once
#include "Processor.h"

namespace dsp
{
constexpr int fftOrder = 11, fftSize = 1 << fftOrder, hop = fftSize / 4;

inline std::vector<float> hann()
{
    std::vector<float> w (fftSize);
    for (int i = 0; i < fftSize; ++i)
        w[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) fftSize);
    return w;
}

// Average magnitude spectrum of a stretch of pure noise
inline std::vector<float> noiseProfile (const juce::AudioBuffer<float>& in, int start, int end)
{
    if (end - start < fftSize) return {};
    juce::dsp::FFT fft (fftOrder);
    const auto window = hann();
    std::vector<float> sum (fftSize / 2 + 1, 0.0f), data (fftSize * 2);
    int frames = 0;
    for (int ch = 0; ch < in.getNumChannels(); ++ch)
        for (int pos = start; pos + fftSize <= end; pos += hop, ++frames)
        {
            std::fill (data.begin(), data.end(), 0.0f);
            for (int i = 0; i < fftSize; ++i)
                data[(size_t) i] = in.getSample (ch, pos + i) * window[(size_t) i];
            fft.performFrequencyOnlyForwardTransform (data.data());
            for (size_t b = 0; b < sum.size(); ++b) sum[b] += data[b];
        }
    for (auto& v : sum) v /= (float) frames;
    return sum;
}

// Noise spectrum estimated from the quietest tenth of the clip
inline std::vector<float> autoProfile (const juce::AudioBuffer<float>& in)
{
    std::vector<std::pair<float, int>> frames;
    for (int pos = 0; pos + fftSize <= in.getNumSamples(); pos += hop)
    {
        float level = 0.0f;
        for (int ch = 0; ch < in.getNumChannels(); ++ch)
            level = juce::jmax (level, in.getRMSLevel (ch, pos, fftSize));
        if (level > 1.0e-6f) frames.push_back ({ level, pos });    // digital silence says nothing
    }
    if (frames.empty()) return {};
    std::sort (frames.begin(), frames.end());
    const size_t wanted = juce::jlimit ((size_t) 1, (size_t) 400, frames.size() / 10);
    std::vector<float> sum (fftSize / 2 + 1, 0.0f);
    for (size_t i = 0; i < wanted; ++i)
    {
        const auto one = noiseProfile (in, frames[i].second, frames[i].second + fftSize);
        for (size_t b = 0; b < sum.size(); ++b) sum[b] += one[b];
    }
    for (auto& v : sum) v *= 1.3f / (float) wanted;
    return sum;
}

// Offline peak limiter: the gain eases down before each peak and recovers after it
inline void limit (juce::AudioBuffer<float>& buffer, int start, int end, double rate, float ceiling)
{
    const int length = end - start;
    if (length <= 0) return;
    std::vector<float> gain ((size_t) length, 1.0f);
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        const float* d = buffer.getReadPointer (ch, start);
        for (int i = 0; i < length; ++i)
            if (std::abs (d[i]) > ceiling)
                gain[(size_t) i] = juce::jmin (gain[(size_t) i], ceiling / std::abs (d[i]));
    }
    auto smooth = [&gain] (int from, int to, int step, float keep)
    {
        float envelope = 1.0f;
        for (int i = from; i != to; i += step)
        {
            envelope = juce::jmin (gain[(size_t) i], 1.0f - (1.0f - envelope) * keep);
            gain[(size_t) i] = envelope;
        }
    };
    smooth (length - 1, -1, -1, (float) std::exp (-1.0 / (rate * 0.002)));   // attack
    smooth (0, length, 1, (float) std::exp (-1.0 / (rate * 0.06)));          // release
    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        juce::FloatVectorOperations::multiply (buffer.getWritePointer (ch, start), gain.data(), length);
}

// Spectral gate with weighted overlap-add; amount 0..1
inline void denoise (juce::AudioBuffer<float>& buffer, int start, int end,
                     const std::vector<float>& profile, float amount)
{
    const int length = end - start;
    if (length <= 0 || profile.size() != fftSize / 2 + 1) return;
    juce::dsp::FFT fft (fftOrder);
    const auto window = hann();
    const float floorGain = juce::Decibels::decibelsToGain (-36.0f * amount);

    for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
    {
        std::vector<float> out ((size_t) length, 0.0f), norm ((size_t) length, 0.0f),
                           data (fftSize * 2), smooth (profile.size(), 1.0f);
        const float* src = buffer.getReadPointer (ch, start);

        for (int pos = -(fftSize - hop); pos < length; pos += hop)
        {
            std::fill (data.begin(), data.end(), 0.0f);
            for (int i = 0; i < fftSize; ++i)
                if (pos + i >= 0 && pos + i < length)
                    data[(size_t) i] = src[pos + i] * window[(size_t) i];
            fft.performRealOnlyForwardTransform (data.data(), true);

            for (size_t b = 0; b < profile.size(); ++b)
            {
                const float mag = std::hypot (data[2 * b], data[2 * b + 1]);
                const float target = juce::jlimit (floorGain, 1.0f,
                                                   1.0f - (1.0f + amount) * profile[b] / (mag + 1.0e-9f));
                smooth[b] = target > smooth[b] ? target : 0.6f * smooth[b] + 0.4f * target;
                data[2 * b] *= smooth[b];
                data[2 * b + 1] *= smooth[b];
            }
            fft.performRealOnlyInverseTransform (data.data());

            for (int i = 0; i < fftSize; ++i)
                if (pos + i >= 0 && pos + i < length)
                {
                    out[(size_t) (pos + i)] += data[(size_t) i] * window[(size_t) i];
                    norm[(size_t) (pos + i)] += window[(size_t) i] * window[(size_t) i];
                }
        }
        float* dst = buffer.getWritePointer (ch, start);
        for (int i = 0; i < length; ++i)
            dst[i] = out[(size_t) i] / juce::jmax (1.0e-6f, norm[(size_t) i]);
    }
}

// Markers at sudden rises in energy
inline juce::Array<int> onsets (const juce::AudioBuffer<float>& in, double rate)
{
    juce::Array<int> result;
    const int block = 512, minGap = (int) (rate * 0.09);
    float previous = 0.0f;
    int last = -minGap;
    for (int pos = 0; pos + block <= in.getNumSamples(); pos += block)
    {
        float level = 0.0f;
        for (int ch = 0; ch < in.getNumChannels(); ++ch)
            level = juce::jmax (level, in.getRMSLevel (ch, pos, block));
        if (level > 0.02f && level > previous * 1.8f && pos - last >= minGap)
        {
            result.add (pos);
            last = pos;
        }
        previous = level;
    }
    return result;
}
}
