#include "PluginProcessor.h"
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
    pRageLevel    = apvts.getRawParameterValue (ID::rageLevel);
    pRageMix      = apvts.getRawParameterValue (ID::rageMix);
    pRageOut      = apvts.getRawParameterValue (ID::rageOutput);

    instanceId = registry->registerInstance();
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
    currentSampleRate = sampleRate;
    maxBlock = juce::jmax (32, samplesPerBlock);

    iirEQ.prepare (sampleRate, maxBlock, 2);
    naturalOS = std::make_unique<juce::dsp::Oversampling<float>> (2, 1,
                    juce::dsp::Oversampling<float>::filterHalfBandPolyphaseIIR, true, true);
    naturalOS->initProcessing ((size_t) maxBlock);
    naturalEQ.prepare (sampleRate * 2.0, maxBlock * 2, 2);
    linearEQ.prepare (sampleRate);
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
    for (int b = 0; b < kNumBands; ++b)
        p[(size_t) b] = bandPtrs[(size_t) b].read();
    return p;
}

float UhudshaizerAudioProcessor::getDynamicGainDb (int band) const noexcept
{
    const auto mode = (ProcessingMode) activeConfig.procMode;
    if (bandPtrs[(size_t) band].spectral->load() > 0.5f)
        return spectral.getBandActivityDb (band);
    if (mode == ProcessingMode::ZeroLatency)  return iirEQ.getDynamicGainDb (band);
    if (mode == ProcessingMode::NaturalPhase) return naturalEQ.getDynamicGainDb (band);
    return 0.0f;   // linear phase: dynamic bands act statically (see report)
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

    // external sidechain -> analyzer only
    if (getBusCount (true) > 1)
        if (auto* scBus = getBus (true, 1); scBus != nullptr && scBus->isEnabled())
        {
            auto sc = getBusBuffer (buffer, true, 1);
            if (sc.getNumChannels() > 0)
                analyzer.pushSamples (Analyzer::Sidechain, sc.getArrayOfReadPointers(), sc.getNumChannels(), totalSamples);
        }

    const auto bands = readBandParams();
    const bool spectralWanted = spectral.setBandParams (bands);

    RageEngine::Settings rs;
    rs.rageOn = pRageOn->load() > 0.5f;
    rs.level = juce::jlimit (0, 2, (int) pRageLevel->load());
    rs.mixPercent = pRageMix->load();
    rs.outputDb = pRageOut->load();
    rs.character = (Character) juce::jlimit (0, 2, (int) pCharacter->load());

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

        // ---- input metering / analyzer / dry delay ----
        for (int c = 0; c < nCh; ++c)
        {
            const float peak = juce::FloatVectorOperations::findMaximum (ch[c], n);
            const float trough = juce::FloatVectorOperations::findMinimum (ch[c], n);
            const float m = juce::jmax (std::abs (peak), std::abs (trough));
            if (m > inputPeak[c].load()) inputPeak[c].store (m);
        }
        analyzer.pushSamples (Analyzer::Pre, ch, nCh, n);

        const int delayLen = dryDelay.getNumSamples();
        for (int c = 0; c < nCh; ++c)
        {
            auto* d = dryDelay.getWritePointer (c);
            for (int i = 0; i < n; ++i) d[(dryWritePos + i) % delayLen] = ch[c][i];
        }

        // ---- EQ ----
        switch ((ProcessingMode) activeConfig.procMode)
        {
            case ProcessingMode::ZeroLatency:
                iirEQ.setBandParams (bands);
                iirEQ.process (ch, nCh, n);
                break;
            case ProcessingMode::NaturalPhase:
            {
                naturalEQ.setBandParams (bands);
                juce::dsp::AudioBlock<float> block (ch, (size_t) nCh, (size_t) n);
                auto up = naturalOS->processSamplesUp (block);
                float* upCh[2] { up.getChannelPointer (0), nCh > 1 ? up.getChannelPointer (1) : nullptr };
                naturalEQ.process (upCh, nCh, (int) up.getNumSamples());
                naturalOS->processSamplesDown (block);
                break;
            }
            case ProcessingMode::LinearPhase:
                linearEQ.process (ch, nCh, n);
                break;
        }

        if (activeConfig.spectral)
            spectral.process (ch, nCh, n);

        // ---- character + Rage (oversampled) ----
        {
            juce::dsp::AudioBlock<float> block (ch, (size_t) nCh, (size_t) n);
            rage.process (block, rs);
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
        analyzer.pushSamples (Analyzer::Post, ch, nCh, n);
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
    midiLearn.dispatchPending();

    {
        const juce::SpinLock::ScopedLockType sl (nameLock);
        if (pendingTrackName.isNotEmpty()) { instanceName = pendingTrackName; pendingTrackName.clear(); }
    }

    const auto bands = readBandParams();
    linearEQ.requestDesign (bands, LinearPhaseEQ::lengthForChoice ((int) pLpLength->load()));
    updateAutoGain (bands);

    if (++timerTicks % 6 == 0)
        publishInstance (bands);
}

void UhudshaizerAudioProcessor::updateAutoGain (const std::array<BandParams, kNumBands>& p)
{
    // Loudness-weighted mean of the EQ curve between 40 Hz and 16 kHz -> inverse gain.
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
    autoGainDb.store ((float) juce::jlimit (-24.0, 24.0, -sum / wsum));
}

void UhudshaizerAudioProcessor::publishInstance (const std::array<BandParams, kNumBands>& p)
{
    CurveCalculator calc;
    calc.build (p, currentSampleRate, false);
    std::vector<float> curve ((size_t) Analyzer::kDisplayPoints);
    for (int i = 0; i < Analyzer::kDisplayPoints; ++i)
        curve[(size_t) i] = (float) calc.totalDb (Analyzer::pointToFrequency (i));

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
    setBandParam (b, ID::slope, (type == FilterType::LowPass || type == FilterType::HighPass) ? 3.0f : 1.0f);
    setBandParam (b, ID::stereo, 0.0f);
    setBandParam (b, ID::dynOn, 0.0f);
    setBandParam (b, ID::spectral, 0.0f);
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
        setBandParam (b, ID::slope, (float) bp.slopeIndex);
        setBandParam (b, ID::stereo, (float) (int) bp.stereo);
        setBandParam (b, ID::dynOn, 0.0f);
        setBandParam (b, ID::spectral, 0.0f);
        setBandParam (b, ID::solo, 0.0f);
        setBandParam (b, ID::bypass, 0.0f);
        setBandParam (b, ID::used, 1.0f);
    }
}

static const char* const kBandSuffixes[] { ID::type, ID::freq, ID::gain, ID::q, ID::slope, ID::stereo, ID::dynOn,
                                           ID::dynRange, ID::threshold, ID::attack, ID::release, ID::spectral };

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
    extra.appendChild (analyzerTree, nullptr);

    state.removeChild (state.getChildWithName ("Extra"), nullptr);
    state.appendChild (extra, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void UhudshaizerAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr) return;
    auto tree = juce::ValueTree::fromXml (*xml);
    if (! tree.hasType (apvts.state.getType())) return;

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
        }
    }
}

juce::AudioProcessorEditor* UhudshaizerAudioProcessor::createEditor()
{
    return new UhudshaizerAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new UhudshaizerAudioProcessor();
}
