#include "RageEngine.h"

namespace uhud
{
    RageEngine::LevelShape RageEngine::shapeForLevel (int level) noexcept
    {
        switch (juce::jlimit (0, 2, level))
        {
            //               drive  bias   fold   ceiling mix   makeup dB
            case 0:  return { 1.9f, 0.00f, 0.00f, 1.00f, 0.55f, -2.5f };  // СЛАБО: light saturation
            case 1:  return { 5.5f, 0.12f, 0.10f, 0.88f, 0.85f, -9.5f };  // СРЕДНЕ: waveshaping, peak squash
            default: return { 22.0f, 0.22f, 0.38f, 0.66f, 1.00f, -9.0f }; // СО ВСЕЙ СИЛЫ: fold + hard clip
        }
    }

    float RageEngine::shapeSample (float x, const LevelShape& p) noexcept
    {
        const float d = x * p.drive + p.bias;
        const float soft = std::tanh (d);
        const float folded = std::sin (d);
        float y = soft + p.fold * (folded - soft);
        y = juce::jlimit (-p.ceiling, p.ceiling, y) / p.ceiling;
        return y - std::tanh (p.bias);
    }

    void RageEngine::prepare (double sampleRate, int maxBlockSize, int numChannels)
    {
        baseRate = sampleRate;
        numCh = juce::jlimit (1, 2, numChannels);
        for (size_t i = 0; i < oversamplers.size(); ++i)
        {
            oversamplers[i] = std::make_unique<juce::dsp::Oversampling<float>> (
                (size_t) numCh, i, juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
            oversamplers[i]->initProcessing ((size_t) maxBlockSize);
        }
        resetSmoothers (baseRate * (1 << osIndex));
        reset();
    }

    void RageEngine::resetSmoothers (double rate)
    {
        smoothingRate = rate;
        rageAmount.reset (rate, 0.05);
        for (auto* s : { &drive, &bias, &fold, &ceiling, &levelMix, &makeup })
            s->reset (rate, 0.15);
        userMix.reset (rate, 0.03);
        userOut.reset (rate, 0.03);
        subtleAmount.reset (rate, 0.05);
        warmAmount.reset (rate, 0.05);
        dcR = (float) (1.0 - juce::MathConstants<double>::twoPi * 8.0 / rate);
    }

    void RageEngine::reset() noexcept
    {
        for (auto& o : oversamplers)
            if (o != nullptr) o->reset();
        dcX[0] = dcX[1] = dcY[0] = dcY[1] = 0.0f;
    }

    void RageEngine::setOversamplingIndex (int index) noexcept
    {
        index = juce::jlimit (0, 3, index);
        if (index == osIndex) return;
        osIndex = index;

        // keep the current smoother targets, just re-time them at the new rate
        const float targets[] { rageAmount.getTargetValue(), drive.getTargetValue(), bias.getTargetValue(),
                                fold.getTargetValue(), ceiling.getTargetValue(), levelMix.getTargetValue(),
                                makeup.getTargetValue(), userMix.getTargetValue(), userOut.getTargetValue(),
                                subtleAmount.getTargetValue(), warmAmount.getTargetValue() };
        resetSmoothers (baseRate * (1 << osIndex));
        Smooth* all[] { &rageAmount, &drive, &bias, &fold, &ceiling, &levelMix, &makeup, &userMix, &userOut,
                        &subtleAmount, &warmAmount };
        for (size_t i = 0; i < std::size (all); ++i)
            all[i]->setCurrentAndTargetValue (targets[i]);
        reset();
    }

    int RageEngine::getLatencySamples() const noexcept { return getLatencyForIndex (osIndex); }

    int RageEngine::getLatencyForIndex (int index) const noexcept
    {
        index = juce::jlimit (0, 3, index);
        if (index == 0 || oversamplers[(size_t) index] == nullptr) return 0;
        return juce::roundToInt (oversamplers[(size_t) index]->getLatencyInSamples());
    }

    void RageEngine::process (juce::dsp::AudioBlock<float>& block, const Settings& s) noexcept
    {
        const auto shape = shapeForLevel (s.level);
        rageAmount.setTargetValue (s.rageOn ? 1.0f : 0.0f);
        drive.setTargetValue (shape.drive);
        bias.setTargetValue (shape.bias);
        fold.setTargetValue (shape.fold);
        ceiling.setTargetValue (shape.ceiling);
        levelMix.setTargetValue (shape.mix);
        makeup.setTargetValue (juce::Decibels::decibelsToGain (shape.makeupDb));
        userMix.setTargetValue (juce::jlimit (0.0f, 1.0f, s.mixPercent * 0.01f));
        userOut.setTargetValue (juce::Decibels::decibelsToGain (s.outputDb));
        subtleAmount.setTargetValue (s.character == Character::Subtle ? 1.0f : 0.0f);
        warmAmount.setTargetValue (s.character == Character::Warm ? 1.0f : 0.0f);

        if (osIndex == 0)
        {
            processOversampled (block);
            return;
        }

        auto& os = *oversamplers[(size_t) osIndex];
        auto up = os.processSamplesUp (block);
        processOversampled (up);
        os.processSamplesDown (block);
    }

    void RageEngine::processOversampled (juce::dsp::AudioBlock<float>& block) noexcept
    {
        const int n = (int) block.getNumSamples();
        const int chans = juce::jmin ((int) block.getNumChannels(), 2);

        // Fast path: everything idle and settled -> the stage is an identity.
        const bool idle = ! rageAmount.isSmoothing() && rageAmount.getCurrentValue() == 0.0f
                       && ! subtleAmount.isSmoothing() && subtleAmount.getCurrentValue() == 0.0f
                       && ! warmAmount.isSmoothing() && warmAmount.getCurrentValue() == 0.0f;
        if (idle)
        {
            for (auto* sm : { &drive, &bias, &fold, &ceiling, &levelMix, &makeup, &userMix, &userOut })
                sm->skip (n);
            return;
        }

        float* data[2] { block.getChannelPointer (0), chans > 1 ? block.getChannelPointer (1) : nullptr };

        for (int i = 0; i < n; ++i)
        {
            const float amt = rageAmount.getNextValue();
            const LevelShape p { drive.getNextValue(), bias.getNextValue(), fold.getNextValue(),
                                 ceiling.getNextValue(), levelMix.getNextValue(), 0.0f };
            const float mk = makeup.getNextValue();
            const float um = userMix.getNextValue();
            const float uo = userOut.getNextValue();
            const float sub = subtleAmount.getNextValue();
            const float warm = warmAmount.getNextValue();
            const float biasOffset = std::tanh (p.bias);

            for (int c = 0; c < chans; ++c)
            {
                float x = data[c][i];

                // ---- character ----
                if (sub > 0.0f)
                {
                    const float y = std::tanh (0.55f * x) / 0.55f;
                    x += sub * (y - x);
                }
                if (warm > 0.0f)
                {
                    // asymmetric, even-harmonic tape-like curve
                    const float y = (std::tanh (1.1f * (x + 0.1f)) - std::tanh (0.11f)) / 1.1f;
                    x += warm * (y - x);
                }

                // ---- rage ----
                if (amt > 0.0f)
                {
                    const float d = x * p.drive + p.bias;
                    const float soft = std::tanh (d);
                    float y = soft + p.fold * (std::sin (d) - soft);
                    y = juce::jlimit (-p.ceiling, p.ceiling, y) / p.ceiling - biasOffset;

                    // DC blocker (asymmetric curves create offset)
                    const float dc = y - dcX[c] + dcR * dcY[c];
                    dcX[c] = y;
                    dcY[c] = std::abs (dc) < 1.0e-15f ? 0.0f : dc;
                    y = dc * mk * uo;

                    // safety: soft ceiling at 0 dBFS so the rage path can never explode
                    const float ay = std::abs (y);
                    if (ay > 0.9f)
                        y = std::copysign (0.9f + 0.1f * std::tanh ((ay - 0.9f) * 10.0f), y);

                    const float wet = x + p.mix * um * (y - x);
                    x += amt * (wet - x);
                }

                data[c][i] = x;
            }
        }
    }
}
