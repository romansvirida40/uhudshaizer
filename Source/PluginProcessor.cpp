#include "PluginProcessor.h"
#include "core/Profile.h"
#include "PluginEditor.h"

using namespace uhud;

UhudshaizerAudioProcessor::UhudshaizerAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
                          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, &undoManager, "UHUDSHAIZER", createParameterLayout())
{
    for (int b = 0; b < kNumBands; ++b)
        bandPtrs[(size_t) b].attach (apvts, b);

    pOutGain      = apvts.getRawParameterValue (ID::outputGain);
    pPan          = apvts.getRawParameterValue (ID::outputPan);
    pPhase        = apvts.getRawParameterValue (ID::phaseInvert);
    pAutoGain     = apvts.getRawParameterValue (ID::autoGain);
    pBypass       = apvts.getRawParameterValue (ID::globalBypass);
    pMode         = apvts.getRawParameterValue (ID::procMode);
    pLpLength     = apvts.getRawParameterValue (ID::lpLength);
    pCharacter    = apvts.getRawParameterValue (ID::character);
    pOversampling = apvts.getRawParameterValue (ID::oversampling);
    pRageOn       = apvts.getRawParameterValue (ID::rageOn);
    pRageAmount   = apvts.getRawParameterValue (ID::rageAmount);
    pRageRandom   = apvts.getRawParameterValue (ID::rageRandom);
    pMix          = apvts.getRawParameterValue (ID::mix);
    pWidth        = apvts.getRawParameterValue (ID::width);
    pDelta        = apvts.getRawParameterValue (ID::delta);
    pBellShape    = apvts.getRawParameterValue (ID::bellShape);
    pRageMix      = apvts.getRawParameterValue (ID::rageMix);
    pRageOut      = apvts.getRawParameterValue (ID::rageOutput);

    instanceId = registry->registerInstance (this);
    instanceName = "Uhudshaizer #" + juce::String (instanceId);

    // default UI settings
    uiSettings.setProperty ("scale", 1.0, nullptr);
    uiSettings.setProperty ("range", 12, nullptr);
    uiSettings.setProperty ("piano", true, nullptr);
    uiSettings.setProperty ("collision", false, nullptr);

    startTimerHz (30);
}

UhudshaizerAudioProcessor::~UhudshaizerAudioProcessor()
{
    stopTimer();
    registry->unregisterInstance (instanceId);
}

// ============================================================================================
bool UhudshaizerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();
    if (in != out) return false;
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);
        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }
    return true;
}

void UhudshaizerAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    forceTimerRefresh.store (true);     // the engines were re-prepared: re-send designs on the next tick
    currentSampleRate = sampleRate;
    maxBlock = juce::jmax (32, samplesPerBlock);

    iirEQ.prepare (sampleRate, maxBlock, 2);
    naturalOS = std::make_unique<juce::dsp::Oversampling<float>> (2, 1,
                    juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    naturalOS->initProcessing ((size_t) maxBlock);
    sidechainOS = std::make_unique<juce::dsp::Oversampling<float>> (2, 1,
                    juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    sidechainOS->initProcessing ((size_t) maxBlock);
    naturalEQ.prepare (sampleRate * 2.0, maxBlock * 2, 2);
    linearEQ.prepare (sampleRate);
    lpDynamicEQ.prepare (sampleRate, maxBlock, 2);
    spectral.prepare (sampleRate);
    rage.prepare (sampleRate, maxBlock, 2);
    analyzer.prepare (sampleRate);

    dryDelay.setSize (2, 1 << 16);
    dryDelay.clear();
    dryWritePos = 0;
    dryScratch.setSize (2, maxBlock);

    outGainL.reset (sampleRate, 0.03);
    outGainR.reset (sampleRate, 0.03);
    bypassMix.reset (sampleRate, 0.03);
    phaseSign.reset (sampleRate, 0.02);
    mixSmooth.reset (sampleRate, 0.03);
    widthSmooth.reset (sampleRate, 0.03);
    deltaSmooth.reset (sampleRate, 0.02);
    mixSmooth.setCurrentAndTargetValue (pMix->load() * 0.01f);
    widthSmooth.setCurrentAndTargetValue (pWidth->load() * 0.01f);
    deltaSmooth.setCurrentAndTargetValue (pDelta->load() > 0.5f ? 1.0f : 0.0f);
    sideScratch.assign ((size_t) maxBlock, 0.0f);
    transitionGain.assign ((size_t) maxBlock, 1.0f);
    inPower.store (0.0); outPower.store (0.0);
    randomSamplesLeft = 0;
    outGainL.setCurrentAndTargetValue (1.0f);
    outGainR.setCurrentAndTargetValue (1.0f);
    bypassMix.setCurrentAndTargetValue (pBypass->load() > 0.5f ? 1.0f : 0.0f);
    phaseSign.setCurrentAndTargetValue (pPhase->load() > 0.5f ? -1.0f : 1.0f);

    const auto bands = readBandParams();
    linearEQ.requestDesign (bands, LinearPhaseEQ::lengthForChoice ((int) pLpLength->load()));

    Config c;
    c.procMode = (int) pMode->load();
    c.lpLength = (int) pLpLength->load();
    c.osIndex  = (int) pOversampling->load();
    c.spectral = spectral.setBandParams (bands);
    activeConfig = pendingConfig = c;
    applyConfig (c);
    transition = c.procMode == (int) ProcessingMode::LinearPhase ? Transition::WaitingReady : Transition::None;

    reportedLatency = computeLatency (c);
    setLatencySamples (reportedLatency);
}

void UhudshaizerAudioProcessor::releaseResources() {}

int UhudshaizerAudioProcessor::computeLatency (const Config& c) const noexcept
{
    int l = 0;
    if (c.procMode == (int) ProcessingMode::NaturalPhase && naturalOS != nullptr)
        l += juce::roundToInt (naturalOS->getLatencyInSamples());
    else if (c.procMode == (int) ProcessingMode::LinearPhase)
        l += LinearPhaseEQ::lengthForChoice (c.lpLength) / 2 + LinearPhaseEQ::kBlock;
    if (c.spectral)
        l += SpectralDynamics::getLatencySamples();
    l += rage.getLatencyForIndex (c.osIndex);
    return l;
}

void UhudshaizerAudioProcessor::applyConfig (const Config& c) noexcept
{
    iirEQ.reset();
    naturalEQ.reset();
    if (naturalOS != nullptr) naturalOS->reset();
    linearEQ.reset();
    lpDynamicEQ.reset();
    spectral.reset();
    rage.setOversamplingIndex (c.osIndex);
    rage.reset();

    const int l = computeLatency (c);
    primeSamplesLeft = l + 64;
    if (l != reportedLatency)
    {
        reportedLatency = l;
        setLatencySamples (l);
    }
}

std::array<BandParams, kNumBands> UhudshaizerAudioProcessor::readBandParams() const noexcept
{
    std::array<BandParams, kNumBands> p;
    const bool constantQ = pBellShape->load() > 0.5f;
    for (int b = 0; b < kNumBands; ++b)
    {
        p[(size_t) b] = bandPtrs[(size_t) b].read();
        p[(size_t) b].constantQ = constantQ;
    }
    return p;
}

float UhudshaizerAudioProcessor::getDynamicGainDb (int band) const noexcept
{
    const auto mode = (ProcessingMode) activeConfig.procMode;
    if (bandPtrs[(size_t) band].spectral->load() > 0.5f)
        return spectral.getBandActivityDb (band);
    if (mode == ProcessingMode::ZeroLatency)  return iirEQ.getDynamicGainDb (band);
    if (mode == ProcessingMode::NaturalPhase) return naturalEQ.getDynamicGainDb (band);
    return lpDynamicEQ.getDynamicGainDb (band);   // linear phase: dynamic part runs as a minimum-phase delta
}

// ============================================================================================
void UhudshaizerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    midiLearn.processMidi (midi);
    midi.clear();

    const int totalSamples = buffer.getNumSamples();
    auto mainBuffer = getBusBuffer (buffer, false, 0);
    const int nCh = juce::jmin (2, mainBuffer.getNumChannels());
    if (nCh == 0 || totalSamples == 0) return;

    // external sidechain -> analyzer + dynamic-band detectors
    juce::AudioBuffer<float> scBuffer;
    int scCh = 0;
    if (getBusCount (true) > 1)
        if (auto* scBus = getBus (true, 1); scBus != nullptr && scBus->isEnabled())
        {
            scBuffer = getBusBuffer (buffer, true, 1);
            scCh = juce::jmin (2, scBuffer.getNumChannels());
            if (scCh > 0)
                analyzer.pushSamples (Analyzer::Sidechain, scBuffer.getArrayOfReadPointers(), scBuffer.getNumChannels(), totalSamples);
        }

    const auto bands = readBandParams();
    const bool spectralWanted = spectral.setBandParams (bands);

    RageEngine::Settings rs;
    rs.rageOn = pRageOn->load() > 0.5f;
    rs.amount = pRageAmount->load();
    if (rs.rageOn && pRageRandom->load() > 0.5f)
    {
        // random mode: a new amount on every beat of the host (or every 0.5 s when stopped)
        bool newBeat = false;
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition(); pos.hasValue() && pos->getIsPlaying())
                if (auto ppq = pos->getPpqPosition(); ppq.hasValue())
                {
                    const auto beat = (juce::int64) std::floor (*ppq);
                    newBeat = beat != lastRandomBeat;
                    lastRandomBeat = beat;
                    randomSamplesLeft = (int) (currentSampleRate * 10.0);
                }
        randomSamplesLeft -= totalSamples;
        if (randomSamplesLeft <= 0) { newBeat = true; randomSamplesLeft = (int) (currentSampleRate * 0.5); }
        if (newBeat) randomAmount = 10.0f + 90.0f * randomGen.nextFloat();
        rs.amount = randomAmount;
    }
    rageAmountNow.store (rs.amount);
    rs.mixPercent = pRageMix->load();
    rs.outputDb = pRageOut->load();
    rs.character = (Character) juce::jlimit (0, kNumCharacters - 1, (int) pCharacter->load());
    mixSmooth.setTargetValue (pMix->load() * 0.01f);
    widthSmooth.setTargetValue (pWidth->load() * 0.01f);
    deltaSmooth.setTargetValue (pDelta->load() > 0.5f ? 1.0f : 0.0f);
    const int analyzerView = analyzerChannelView.load();

    // output targets
    const float pan = pPan->load();
    const float gainDb = pOutGain->load() + (pAutoGain->load() > 0.5f ? autoGainDb.load() : 0.0f);
    const float g = juce::Decibels::decibelsToGain (gainDb);
    outGainL.setTargetValue (g * (pan > 0.0f ? 1.0f - pan : 1.0f));
    outGainR.setTargetValue (g * (pan < 0.0f ? 1.0f + pan : 1.0f));
    phaseSign.setTargetValue (pPhase->load() > 0.5f ? -1.0f : 1.0f);
    bypassMix.setTargetValue (pBypass->load() > 0.5f ? 1.0f : 0.0f);

    Config target;
    target.procMode = juce::jlimit (0, 2, (int) pMode->load());
    target.lpLength = juce::jlimit (0, 2, (int) pLpLength->load());
    target.osIndex  = juce::jlimit (0, 3, (int) pOversampling->load());
    target.spectral = spectralWanted;
    pendingConfig = target;
    if (transition == Transition::None && target != activeConfig)
        transition = Transition::FadingOut;

    for (int start = 0; start < totalSamples; start += maxBlock)
    {
        const int n = juce::jmin (maxBlock, totalSamples - start);
        float* ch[2] { mainBuffer.getWritePointer (0, start), nCh > 1 ? mainBuffer.getWritePointer (1, start) : nullptr };
        float* sc[2] { nullptr, nullptr };
        for (int c = 0; c < scCh; ++c) sc[c] = scBuffer.getWritePointer (c, start);
        const float* const* scIn = scCh > 0 ? sc : nullptr;

        // ---- input metering / analyzer / dry delay ----
        for (int c = 0; c < nCh; ++c)
        {
            const float peak = juce::FloatVectorOperations::findMaximum (ch[c], n);
            const float trough = juce::FloatVectorOperations::findMinimum (ch[c], n);
            const float m = juce::jmax (std::abs (peak), std::abs (trough));
            if (m > inputPeak[c].load()) inputPeak[c].store (m);
        }
        pushAnalyzer (Analyzer::Pre, ch, nCh, n, analyzerView);
        {
            double sum = 0.0;
            for (int c = 0; c < nCh; ++c)
                for (int i = 0; i < n; ++i) sum += (double) ch[c][i] * ch[c][i] / nCh;
            inPower.store (inPower.load() + sum);
        }

        for (int c = 0; c < nCh; ++c)
        {
            const int dLen = dryDelay.getNumSamples();
            auto* d = dryDelay.getWritePointer (c);
            for (int i = 0; i < n; ++i) d[(dryWritePos + i) % dLen] = ch[c][i];
        }

        // ---- EQ ----
        switch ((ProcessingMode) activeConfig.procMode)
        {
            case ProcessingMode::ZeroLatency:
                iirEQ.setBandParams (bands);
                iirEQ.process (ch, nCh, n, scIn, scCh);
                break;
            case ProcessingMode::NaturalPhase:
            {
                naturalEQ.setBandParams (bands);
                juce::dsp::AudioBlock<float> block (ch, (size_t) nCh, (size_t) n);
                auto up = naturalOS->processSamplesUp (block);
                float* upCh[2] { up.getChannelPointer (0), nCh > 1 ? up.getChannelPointer (1) : nullptr };
                const float* scUp[2] { nullptr, nullptr };
                if (scCh > 0)
                {
                    juce::dsp::AudioBlock<float> scBlock (sc, (size_t) scCh, (size_t) n);
                    auto scUpBlock = sidechainOS->processSamplesUp (scBlock);
                    for (int c = 0; c < scCh; ++c) scUp[c] = scUpBlock.getChannelPointer ((size_t) c);
                }
                naturalEQ.process (upCh, nCh, (int) up.getNumSamples(), scCh > 0 ? scUp : nullptr, scCh);
                naturalOS->processSamplesDown (block);
                break;
            }
            case ProcessingMode::LinearPhase:
            {
                linearEQ.process (ch, nCh, n);
                // dynamic bands: their gain movement runs as minimum-phase bells after the FIR
                auto dyn = bands;
                bool anyDyn = false;
                for (auto& b : dyn)
                {
                    const bool dynamicGain = b.used && b.dynamic && b.typeHasGain() && ! b.spectral;
                    const bool contentBand = b.used && b.content != Content::All;   // not in the FIR, applied here whole
                    if (! dynamicGain && ! contentBand) { b.used = false; continue; }
                    if (! contentBand) b.gain = 0.0f;
                    b.solo = false;
                    anyDyn = true;
                }
                lpDynamicEQ.setBandParams (dyn);
                if (anyDyn || lpDynamicActive)
                    lpDynamicEQ.process (ch, nCh, n, scIn, scCh);
                lpDynamicActive = anyDyn;
                break;
            }
        }

        if (activeConfig.spectral)
            spectral.process (ch, nCh, n, scIn, scCh);

        // ---- character + Rage (oversampled) ----
        {
            juce::dsp::AudioBlock<float> block (ch, (size_t) nCh, (size_t) n);
            rage.process (block, rs);
        }

        {
            double sum = 0.0;
            for (int c = 0; c < nCh; ++c)
                for (int i = 0; i < n; ++i) sum += (double) ch[c][i] * ch[c][i] / nCh;
            outPower.store (outPower.load() + sum);
        }

        // ---- stereo width ----
        if (nCh > 1 && (widthSmooth.isSmoothing() || std::abs (widthSmooth.getTargetValue() - 1.0f) > 1.0e-4f))
            for (int i = 0; i < n; ++i)
            {
                const float w = widthSmooth.getNextValue();
                const float m = 0.5f * (ch[0][i] + ch[1][i]), sd = 0.5f * (ch[0][i] - ch[1][i]) * w;
                ch[0][i] = m + sd;
                ch[1][i] = m - sd;
            }
        else
            widthSmooth.skip (n);

        // ---- mix / delta against the latency-compensated dry signal ----
        const int delayLen = dryDelay.getNumSamples();
        const bool needDry = mixSmooth.isSmoothing() || mixSmooth.getTargetValue() < 0.9999f
                          || deltaSmooth.isSmoothing() || deltaSmooth.getTargetValue() > 0.0f;
        if (needDry)
        {
            const int readStart = dryWritePos - reportedLatency;
            for (int i = 0; i < n; ++i)
            {
                const float mx = mixSmooth.getNextValue();
                const float dl = deltaSmooth.getNextValue();
                const int idx = ((readStart + i) % delayLen + delayLen) % delayLen;
                for (int c = 0; c < nCh; ++c)
                {
                    const float dry = dryDelay.getSample (c, idx);
                    const float wet = ch[c][i];
                    const float mixed = dry + mx * (wet - dry);
                    ch[c][i] = mixed + dl * ((wet - dry) - mixed);   // delta: only what the plugin changes
                }
            }
        }
        else
        {
            mixSmooth.skip (n);
            deltaSmooth.skip (n);
        }

        // ---- output gain / pan / phase ----
        for (int i = 0; i < n; ++i)
        {
            const float ps = phaseSign.getNextValue();
            const float gl = outGainL.getNextValue() * ps;
            const float gr = outGainR.getNextValue() * ps;
            ch[0][i] *= gl;
            if (nCh > 1) ch[1][i] *= gr;
        }

        // ---- structural transitions (mode / oversampling / spectral latency changes) ----
        if (transition == Transition::FadingOut)
        {
            for (int c = 0; c < nCh; ++c)
                for (int i = 0; i < n; ++i)
                    ch[c][i] *= 1.0f - (float) (i + 1) / (float) n;
            activeConfig = pendingConfig;
            applyConfig (activeConfig);
            transition = Transition::WaitingReady;
        }
        else if (transition == Transition::WaitingReady)
        {
            for (int c = 0; c < nCh; ++c)
                juce::FloatVectorOperations::clear (ch[c], n);
            primeSamplesLeft -= n;
            const bool ready = primeSamplesLeft <= 0
                            && (activeConfig.procMode != (int) ProcessingMode::LinearPhase
                            || (linearEQ.isReady()
                                && linearEQ.getLatencySamples() == LinearPhaseEQ::lengthForChoice (activeConfig.lpLength) / 2 + LinearPhaseEQ::kBlock));
            if (ready) transition = Transition::FadingIn;
        }
        else if (transition == Transition::FadingIn)
        {
            for (int c = 0; c < nCh; ++c)
                for (int i = 0; i < n; ++i)
                    ch[c][i] *= (float) i / (float) n;
            transition = (pendingConfig != activeConfig) ? Transition::FadingOut : Transition::None;
        }

        // ---- global bypass (latency compensated dry) ----
        if (bypassMix.isSmoothing() || bypassMix.getTargetValue() > 0.0f)
        {
            const int readStart = dryWritePos - reportedLatency;
            for (int i = 0; i < n; ++i)
            {
                const float b = bypassMix.getNextValue();
                const int idx = ((readStart + i) % delayLen + delayLen) % delayLen;
                for (int c = 0; c < nCh; ++c)
                {
                    const float dry = dryDelay.getSample (c, idx);
                    ch[c][i] += b * (dry - ch[c][i]);
                }
            }
        }
        dryWritePos = (dryWritePos + n) % delayLen;

        // ---- safety: never let NaN / Inf reach the host ----
        bool bad = false;
        for (int c = 0; c < nCh && ! bad; ++c)
            for (int i = 0; i < n; ++i)
                if (! std::isfinite (ch[c][i])) { bad = true; break; }
        if (bad)
        {
            for (int c = 0; c < nCh; ++c) juce::FloatVectorOperations::clear (ch[c], n);
            applyConfig (activeConfig);
        }

        for (int c = 0; c < nCh; ++c)
        {
            const float m = juce::jmax (std::abs (juce::FloatVectorOperations::findMaximum (ch[c], n)),
                                        std::abs (juce::FloatVectorOperations::findMinimum (ch[c], n)));
            if (m > outputPeak[c].load()) outputPeak[c].store (m);
        }
        pushAnalyzer (Analyzer::Post, ch, nCh, n, analyzerView);
    }

    // mono -> keep channel count consistent with the host buffer
    for (int c = nCh; c < mainBuffer.getNumChannels(); ++c)
        mainBuffer.clear (c, 0, totalSamples);
}

juce::AudioProcessorParameter* UhudshaizerAudioProcessor::getBypassParameter() const
{
    return apvts.getParameter (ID::globalBypass);
}

void UhudshaizerAudioProcessor::updateTrackProperties (const TrackProperties& properties)
{
    // may arrive on any thread: hand it to the message-thread timer
    const juce::SpinLock::ScopedLockType sl (nameLock);
    if (properties.name.isNotEmpty())
        pendingTrackName = properties.name;
}

// ============================================================================================
void UhudshaizerAudioProcessor::timerCallback()
{
    UHUD_PROF (4);
    midiLearn.dispatchPending();

    {
        const juce::SpinLock::ScopedLockType sl (nameLock);
        if (pendingTrackName.isNotEmpty()) { instanceName = pendingTrackName; pendingTrackName.clear(); }
    }

    const auto bands = readBandParams();

    // most of the time nothing changed: skip the curve work entirely (every instance in a project runs this)
    std::vector<float> key;
    key.reserve (kNumBands * 12 + 4);
    key.push_back (pLpLength->load());
    key.push_back ((float) currentSampleRate);
    key.push_back ((float) (int) activeConfig.procMode);
    for (auto& b : bands)
    {
        if (! b.used) { key.push_back (-1.0f); continue; }
        key.insert (key.end(), { (float) (int) b.type, b.freq, b.gain, b.q, b.slopeDb, (float) (int) b.stereo,
                                 b.bypass ? 1.0f : 0.0f, b.solo ? 1.0f : 0.0f, b.constantQ ? 1.0f : 0.0f,
                                 (float) (int) b.content, b.dynamic ? 1.0f : 0.0f });
    }
    const bool bandsChanged = key != timerBandKey || forceTimerRefresh.exchange (false);
    if (bandsChanged)
    {
        timerBandKey = std::move (key);
        publishCurveDirty = true;
        linearEQ.requestDesign (bands, LinearPhaseEQ::lengthForChoice ((int) pLpLength->load()));
    }
    updateAutoGain (bands, bandsChanged);

    if (++timerTicks % 6 == 0)
    {
        publishInstance (bands, publishCurveDirty || publishedCurve.empty());
        publishCurveDirty = false;
    }
}

void UhudshaizerAudioProcessor::pushAnalyzer (Analyzer::Source src, float* const* ch, int nCh, int n, int view) noexcept
{
    if (view == 0 || nCh < 2 || n > (int) sideScratch.size())
    {
        analyzer.pushSamples (src, ch, nCh, n);
        return;
    }
    for (int i = 0; i < n; ++i)
        sideScratch[(size_t) i] = 0.5f * (view == 1 ? ch[0][i] + ch[1][i] : ch[0][i] - ch[1][i]);
    const float* one[1] { sideScratch.data() };
    analyzer.pushSamples (src, one, 1, n);
}

void UhudshaizerAudioProcessor::updateAutoGain (const std::array<BandParams, kNumBands>& p, bool bandsChanged)
{
    // 1) measured: long-term power before vs. after the processing (excludes output gain)
    {
        const double in = inPower.exchange (0.0), out = outPower.exchange (0.0);
        const double a = 0.06;      // ~0.5 s smoothing at 30 Hz
        smoothedIn  += a * (in  - smoothedIn);
        smoothedOut += a * (out - smoothedOut);
        if (smoothedIn > 1.0e-6 && smoothedOut > 1.0e-6)
        {
            autoGainDb.store ((float) juce::jlimit (-24.0, 24.0, 10.0 * std::log10 (smoothedIn / smoothedOut)));
            return;
        }
    }
    // 2) silence: estimate from the EQ curve (only needs redoing when the bands changed)
    // Loudness-weighted mean of the EQ curve between 40 Hz and 16 kHz -> inverse gain.
    if (! bandsChanged && silentAutoGainValid)
    {
        autoGainDb.store (silentAutoGain);
        return;
    }
    CurveCalculator calc;
    calc.build (p, currentSampleRate, activeConfig.procMode == (int) ProcessingMode::LinearPhase);
    double sum = 0.0, wsum = 0.0;
    for (int i = 0; i < 48; ++i)
    {
        const double f = 40.0 * std::pow (16000.0 / 40.0, i / 47.0);
        const double w = (f > 200.0 && f < 6000.0) ? 1.0 : 0.5;   // mid-weighted
        const double db = juce::jlimit (-48.0, 48.0, calc.totalDb (f));
        sum += db * w;
        wsum += w;
    }
    silentAutoGain = (float) juce::jlimit (-24.0, 24.0, -sum / wsum);
    silentAutoGainValid = true;
    autoGainDb.store (silentAutoGain);
}

void UhudshaizerAudioProcessor::publishInstance (const std::array<BandParams, kNumBands>& p, bool curveChanged)
{
    if (curveChanged)
    {
        CurveCalculator calc;
        calc.build (p, currentSampleRate, false);
        publishedCurve.resize ((size_t) Analyzer::kDisplayPoints);
        for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
            publishedCurve[(size_t) i] = (float) calc.totalDb (Analyzer::pointToFrequency (i));
    }
    const auto& curve = publishedCurve;

    // spectrum without tilt: undo the display tilt
    std::vector<float> spec = analyzer.getSpectrum (Analyzer::Post);
    for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
        spec[(size_t) i] -= analyzer.settings.tiltDbPerOct * std::log2 (Analyzer::pointToFrequency (i) / 1000.0f);

    registry->update (instanceId, instanceName, spec, curve);
}

double UhudshaizerAudioProcessor::getTotalResponseDb (const std::array<BandParams, kNumBands>& p, double f, int) const
{
    CurveCalculator calc;
    calc.build (p, currentSampleRate, activeConfig.procMode == (int) ProcessingMode::LinearPhase);
    return calc.totalDb (f);
}

// ============================================================================================
// Band helpers
int UhudshaizerAudioProcessor::findFreeBand() const
{
    for (int b = 0; b < kNumBands; ++b)
        if (bandPtrs[(size_t) b].used->load() < 0.5f) return b;
    return -1;
}

void UhudshaizerAudioProcessor::setBandParam (int band, const char* suffix, float plainValue)
{
    if (auto* p = apvts.getParameter (ID::band (band, suffix)))
    {
        p->beginChangeGesture();
        p->setValueNotifyingHost (p->convertTo0to1 (plainValue));
        p->endChangeGesture();
    }
}

int UhudshaizerAudioProcessor::createBand (FilterType type, float freq, float gain, float q)
{
    const int b = findFreeBand();
    if (b < 0) return -1;
    undoManager.beginNewTransaction ("Create band");
    setBandParam (b, ID::type, (float) (int) type);
    setBandParam (b, ID::freq, freq);
    setBandParam (b, ID::gain, gain);
    setBandParam (b, ID::q, q);
    setBandParam (b, ID::slope, (type == FilterType::LowPass || type == FilterType::HighPass) ? 24.0f : 12.0f);
    setBandParam (b, ID::content, 0.0f);
    setBandParam (b, ID::stereo, 0.0f);
    setBandParam (b, ID::dynOn, 0.0f);
    setBandParam (b, ID::spectral, 0.0f);
    setBandParam (b, ID::sidechain, 0.0f);
    setBandParam (b, ID::solo, 0.0f);
    setBandParam (b, ID::bypass, 0.0f);
    setBandParam (b, ID::used, 1.0f);
    return b;
}

void UhudshaizerAudioProcessor::deleteBand (int band)
{
    if (! juce::isPositiveAndBelow (band, kNumBands)) return;
    undoManager.beginNewTransaction ("Delete band");
    setBandParam (band, ID::used, 0.0f);
    setBandParam (band, ID::solo, 0.0f);
    setBandParam (band, ID::gain, 0.0f);
    setBandParam (band, ID::dynOn, 0.0f);
    setBandParam (band, ID::spectral, 0.0f);
    setBandParam (band, ID::sidechain, 0.0f);
    setBandParam (band, ID::bypass, 0.0f);
}

void UhudshaizerAudioProcessor::applyBands (const std::vector<BandParams>& list, bool replaceExisting)
{
    undoManager.beginNewTransaction ("Apply bands");
    if (replaceExisting)
        for (int b = 0; b < kNumBands; ++b)
            if (bandPtrs[(size_t) b].used->load() > 0.5f)
                setBandParam (b, ID::used, 0.0f);

    for (auto& bp : list)
    {
        const int b = findFreeBand();
        if (b < 0) break;
        setBandParam (b, ID::type, (float) (int) bp.type);
        setBandParam (b, ID::freq, bp.freq);
        setBandParam (b, ID::gain, bp.gain);
        setBandParam (b, ID::q, bp.q);
        setBandParam (b, ID::slope, bp.slopeDb);
        setBandParam (b, ID::content, (float) (int) bp.content);
        setBandParam (b, ID::stereo, (float) (int) bp.stereo);
        setBandParam (b, ID::dynOn, bp.dynamic ? 1.0f : 0.0f);
        if (bp.dynamic)
        {
            setBandParam (b, ID::dynRange, bp.dynRange);
            setBandParam (b, ID::threshold, bp.threshold);
            setBandParam (b, ID::attack, bp.attackMs);
            setBandParam (b, ID::release, bp.releaseMs);
            setBandParam (b, ID::ratio, bp.ratio);
            setBandParam (b, ID::dynBelow, bp.dynBelow ? 1.0f : 0.0f);
        }
        setBandParam (b, ID::spectral, 0.0f);
        setBandParam (b, ID::solo, 0.0f);
        setBandParam (b, ID::bypass, 0.0f);
        setBandParam (b, ID::used, 1.0f);
    }
}

static const char* const kBandSuffixes[] { ID::type, ID::freq, ID::gain, ID::q, ID::slope, ID::stereo, ID::dynOn,
                                           ID::dynRange, ID::threshold, ID::attack, ID::release, ID::spectral, ID::sidechain,
                                           ID::ratio, ID::dynBelow, ID::content };

juce::String UhudshaizerAudioProcessor::bandToString (int band) const
{
    juce::XmlElement xml ("UhudshaizerBand");
    for (auto* s : kBandSuffixes)
        if (auto* p = apvts.getParameter (ID::band (band, s)))
            xml.setAttribute (s, p->convertFrom0to1 (p->getValue()));
    return xml.toString();
}

bool UhudshaizerAudioProcessor::bandFromString (int band, const juce::String& text)
{
    auto xml = juce::XmlDocument::parse (text);
    if (xml == nullptr || ! xml->hasTagName ("UhudshaizerBand")) return false;
    undoManager.beginNewTransaction ("Paste band");
    for (auto* s : kBandSuffixes)
        if (xml->hasAttribute (s))
            setBandParam (band, s, (float) xml->getDoubleAttribute (s));
    setBandParam (band, ID::used, 1.0f);
    return true;
}

int UhudshaizerAudioProcessor::duplicateBand (int band)
{
    const int target = findFreeBand();
    if (target < 0 || ! juce::isPositiveAndBelow (band, kNumBands)) return -1;
    bandFromString (target, bandToString (band));
    // place the copy a third of an octave higher so both stay visible
    const float f = bandPtrs[(size_t) band].freq->load();
    setBandParam (target, ID::freq, juce::jlimit (10.0f, 30000.0f, f * std::exp2 (1.0f / 3.0f)));
    return target;
}

void UhudshaizerAudioProcessor::copyAllBandsTo (UhudshaizerAudioProcessor& other) const
{
    other.undoManager.beginNewTransaction ("Bands from another instance");
    for (int b = 0; b < kNumBands; ++b)
    {
        const bool used = bandPtrs[(size_t) b].used->load() > 0.5f;
        if (used)
        {
            other.bandFromString (b, bandToString (b));
            other.setBandParam (b, ID::bypass, bandPtrs[(size_t) b].bypass->load());
        }
        else
        {
            other.setBandParam (b, ID::used, 0.0f);
        }
        other.setBandParam (b, ID::solo, 0.0f);
    }
}

void UhudshaizerAudioProcessor::sortBandsByFrequency()
{
    struct Item { float freq; juce::String data; bool bypass; };
    std::vector<Item> items;
    for (int b = 0; b < kNumBands; ++b)
        if (bandPtrs[(size_t) b].used->load() > 0.5f)
            items.push_back ({ bandPtrs[(size_t) b].freq->load(), bandToString (b), bandPtrs[(size_t) b].bypass->load() > 0.5f });
    std::sort (items.begin(), items.end(), [] (auto& a, auto& b) { return a.freq < b.freq; });

    undoManager.beginNewTransaction ("Sort bands");
    for (int b = 0; b < kNumBands; ++b)
    {
        if (b < (int) items.size())
        {
            bandFromString (b, items[(size_t) b].data);
            setBandParam (b, ID::bypass, items[(size_t) b].bypass ? 1.0f : 0.0f);
            setBandParam (b, ID::solo, 0.0f);
        }
        else
        {
            setBandParam (b, ID::used, 0.0f);
        }
    }
}

// ============================================================================================
// A / B
void UhudshaizerAudioProcessor::switchAB()
{
    auto current = apvts.copyState();
    if (! otherSlotState.isValid())
        otherSlotState = current.createCopy();

    auto next = otherSlotState;
    otherSlotState = current;
    currentSlotB = ! currentSlotB;

    // apply parameter-by-parameter so the host sees the changes (and rage stays as it is)
    for (auto child : next)
        if (child.hasType ("PARAM"))
        {
            const auto id = child.getProperty ("id").toString();
            if (id == ID::rageOn) continue;
            if (auto* p = apvts.getParameter (id))
            {
                p->beginChangeGesture();
                p->setValueNotifyingHost (p->convertTo0to1 ((float) child.getProperty ("value")));
                p->endChangeGesture();
            }
        }
}

void UhudshaizerAudioProcessor::copyCurrentToOther()
{
    otherSlotState = apvts.copyState();
}

// ============================================================================================
// State
void UhudshaizerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    juce::ValueTree extra ("Extra");
    extra.setProperty ("preset", presets.getCurrentPresetName(), nullptr);
    extra.setProperty ("slotB", currentSlotB, nullptr);
    extra.appendChild (midiLearn.toValueTree(), nullptr);
    extra.appendChild (uiSettings.createCopy(), nullptr);
    if (otherSlotState.isValid())
    {
        juce::ValueTree other ("OtherSlot");
        other.appendChild (otherSlotState.createCopy(), nullptr);
        extra.appendChild (other, nullptr);
    }

    juce::ValueTree analyzerTree ("Analyzer");
    const auto& a = analyzer.settings;
    analyzerTree.setProperty ("enabled", a.enabled, nullptr);
    analyzerTree.setProperty ("pre", a.showPre, nullptr);
    analyzerTree.setProperty ("post", a.showPost, nullptr);
    analyzerTree.setProperty ("sc", a.showSidechain, nullptr);
    analyzerTree.setProperty ("resolution", a.resolution, nullptr);
    analyzerTree.setProperty ("speed", a.speed, nullptr);
    analyzerTree.setProperty ("tilt", a.tiltDbPerOct, nullptr);
    analyzerTree.setProperty ("view", analyzerChannelView.load(), nullptr);
    extra.appendChild (analyzerTree, nullptr);

    state.removeChild (state.getChildWithName ("Extra"), nullptr);
    state.appendChild (extra, nullptr);
    state.setProperty (stateVersionId, kStateVersion, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void UhudshaizerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    if (! tree.hasType (apvts.state.getType())) return;

    migrateState (tree);
    auto extra = tree.getChildWithName ("Extra").createCopy();
    tree.removeChild (tree.getChildWithName ("Extra"), nullptr);
    apvts.replaceState (tree);

    if (extra.isValid())
    {
        presets.setCurrentPresetName (extra.getProperty ("preset", "Default Setting").toString());
        currentSlotB = extra.getProperty ("slotB", false);
        midiLearn.fromValueTree (extra.getChildWithName ("MidiLearn"));
        auto ui = extra.getChildWithName ("UISettings");
        if (ui.isValid()) uiSettings.copyPropertiesFrom (ui, nullptr);
        auto other = extra.getChildWithName ("OtherSlot");
        if (other.isValid() && other.getNumChildren() > 0) otherSlotState = other.getChild (0).createCopy();

        auto at = extra.getChildWithName ("Analyzer");
        if (at.isValid())
        {
            auto& a = analyzer.settings;
            a.enabled = at.getProperty ("enabled", true);
            a.showPre = at.getProperty ("pre", true);
            a.showPost = at.getProperty ("post", true);
            a.showSidechain = at.getProperty ("sc", false);
            a.resolution = at.getProperty ("resolution", 1);
            a.speed = at.getProperty ("speed", 2);
            a.tiltDbPerOct = at.getProperty ("tilt", 4.5f);
            analyzerChannelView.store ((int) at.getProperty ("view", 0));
        }
    }
}

void UhudshaizerAudioProcessor::migrateState (juce::ValueTree& tree)
{
    // 1.0 / 1.1 stored "slope" as a choice index; 1.2 stores dB/oct and marks the state with a version
    const bool oldFormat = ! tree.hasProperty (stateVersionId);
    for (auto child : tree)
        if (child.hasType ("PARAM") && child.getProperty ("id").toString().endsWith ("_slope"))
            child.setProperty ("value", migrateSlopeValue ((float) child.getProperty ("value"), oldFormat), nullptr);
    tree.setProperty (stateVersionId, kStateVersion, nullptr);
}

juce::AudioProcessorEditor* UhudshaizerAudioProcessor::createEditor()
{
    return new UhudshaizerAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new UhudshaizerAudioProcessor();
}
