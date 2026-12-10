// Uhudshaizer test host.
//  1. In-process tests of the processor (DSP behaviour, latency, state, click-free switching)
//  2. Loads the BUILT VST3 binary through JUCE's VST3 host and repeats the core checks on it
//  3. Renders the editor (normal + 3 Rage levels) to PNG files for visual inspection
//
// Usage: UhudshaizerTests [outputDirForScreenshots]

#include <JuceHeader.h>
#include <set>
#if JUCE_LINUX || JUCE_MAC
 #include <sys/resource.h>
#endif
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include "../Source/core/Detect.h"
#include "../Source/core/ArtistPresets.h"
#include "../Source/core/Profile.h"
#include "../Source/core/Assist.h"

using namespace juce;

static int failures = 0, passes = 0;
static std::unique_ptr<UhudshaizerAudioProcessor> gReference;   // provides plain<->normalised ranges

static void check (bool ok, const String& what, const String& detail = {})
{
    std::cout << (ok ? "  [PASS] " : "  [FAIL] ") << what << (detail.isNotEmpty() ? "  (" + detail + ")" : String()) << std::endl;
    (ok ? passes : failures)++;
}

static constexpr double kFs = 48000.0;
static constexpr int kBlock = 512;

// ---------------------------------------------------------------------------------------------
struct Host
{
    AudioProcessor& p;
    explicit Host (AudioProcessor& proc) : p (proc) {}

    AudioProcessorParameter* find (const String& name)
    {
        for (auto* prm : p.getParameters())
            if (prm->getName (100) == name) return prm;
        std::cout << "  !! parameter not found: " << name << std::endl;
        return nullptr;
    }

    // plain value via a reference layout (same ranges as the plugin)
    void set (const String& name, float plain)
    {
        AudioProcessorParameter* refParam = nullptr;
        for (auto* prm : gReference->getParameters())
            if (prm->getName (100) == name) refParam = prm;
        auto* target = find (name);
        if (refParam == nullptr || target == nullptr) return;
        auto* ranged = dynamic_cast<RangedAudioParameter*> (refParam);
        target->setValueNotifyingHost (ranged->convertTo0to1 (plain));
    }

    void pumpMessages (int ms) { MessageManager::getInstance()->runDispatchLoopUntil (ms); }

    // process a signal generator for n samples, return output (left channel)
    std::vector<float> run (std::function<float (int64)> gen, int numSamples, int64& t, int numChannels = 2)
    {
        std::vector<float> out;
        out.reserve ((size_t) numSamples);
        AudioBuffer<float> buf (jmax (numChannels, p.getTotalNumInputChannels()), kBlock);
        MidiBuffer midi;
        for (int done = 0; done < numSamples; done += kBlock)
        {
            const int n = jmin (kBlock, numSamples - done);
            buf.setSize (buf.getNumChannels(), n, false, false, true);
            buf.clear();
            for (int i = 0; i < n; ++i)
            {
                const float v = gen (t + i);
                for (int c = 0; c < numChannels; ++c) buf.setSample (c, i, v);
            }
            t += n;
            p.processBlock (buf, midi);
            for (int i = 0; i < n; ++i) out.push_back (buf.getSample (0, i));
        }
        return out;
    }
};

static float rmsDb (const std::vector<float>& x, size_t from = 0)
{
    double s = 0; size_t n = 0;
    for (size_t i = from; i < x.size(); ++i) { s += (double) x[i] * x[i]; ++n; }
    return (float) (10.0 * std::log10 (jmax (1.0e-20, s / jmax<size_t> (1, n))));
}

static double goertzelDb (const std::vector<float>& x, size_t from, double freq)
{
    const size_t n = x.size() - from;
    const double w = MathConstants<double>::twoPi * freq / kFs, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = 0; i < n; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (MathConstants<double>::twoPi * (double) i / (double) (n - 1));
        const double s = x[from + i] * win + c * s1 - s2;
        s2 = s1; s1 = s;
    }
    const double power = s1 * s1 + s2 * s2 - c * s1 * s2;
    return 10.0 * std::log10 (jmax (1.0e-30, power)) - 20.0 * std::log10 ((double) n * 0.25);
}

static std::function<float (int64)> sine (double f, float amp)
{
    return [f, amp] (int64 t) { return amp * (float) std::sin (MathConstants<double>::twoPi * f * (double) t / kFs); };
}

static float gainAt (Host& h, double f, float amp = 0.25f)
{
    int64 t = 0;
    auto y = h.run (sine (f, amp), (int) kFs, t);
    const size_t skip = (size_t) (kFs * 0.5);
    return rmsDb (y, skip) - (20.0f * std::log10 (amp / std::sqrt (2.0f)));
}

static void resetBands (Host& h)
{
    for (int b = 1; b <= 24; ++b)
    {
        h.set ("Band " + String (b) + " Used", 0.0f);
        h.set ("Band " + String (b) + " Dynamic", 0.0f);
        h.set ("Band " + String (b) + " Spectral", 0.0f);
        h.set ("Band " + String (b) + " Solo", 0.0f);
    }
    h.set ("Rage Mode", 0.0f);
    h.set ("Processing Mode", 0.0f);
    h.set ("Character", 0.0f);
    h.set ("Output Gain", 0.0f);
}

static void addBand (Host& h, int b, int type, float f, float g, float q, int slope = 1)
{
    const String pre = "Band " + String (b) + " ";
    h.set (pre + "Type", (float) type);
    h.set (pre + "Frequency", f);
    h.set (pre + "Gain", g);
    h.set (pre + "Q", q);
    h.set (pre + "Slope", uhud::migrateSlopeValue ((float) slope, true));   // tests use the classic index notation
    h.set (pre + "Used", 1.0f);
}

// ---------------------------------------------------------------------------------------------
static void runDspSuite (AudioProcessor& proc, const String& label, bool deep)
{
    std::cout << "\n=== DSP suite: " << label << " ===" << std::endl;
    Host h (proc);
    proc.setPlayConfigDetails (2, 2, kFs, kBlock);
    proc.prepareToPlay (kFs, kBlock);
    resetBands (h);
    h.pumpMessages (100);

    // flat
    const float flat = gainAt (h, 1000.0);
    check (std::abs (flat) < 0.3f, "Flat EQ passes 1 kHz at unity", String (flat, 2) + " dB");

    // bell +12 dB @ 1k
    addBand (h, 1, 0, 1000.0f, 12.0f, 1.0f);
    const float bell1k = gainAt (h, 1000.0), bell100 = gainAt (h, 100.0);
    check (std::abs (bell1k - 12.0f) < 0.5f, "Bell +12 dB @1 kHz -> +12 dB", String (bell1k, 2) + " dB");
    check (std::abs (bell100) < 1.0f, "Bell leaves 100 Hz alone", String (bell100, 2) + " dB");

    // high pass 24 dB/oct @ 200
    addBand (h, 2, 4, 200.0f, 0.0f, 0.7071f, 3);
    const float hp50 = gainAt (h, 50.0);
    check (hp50 < -40.0f, "High Pass 24 dB/oct @200 Hz kills 50 Hz", String (hp50, 1) + " dB");
    h.set ("Band 2 Used", 0.0f);

    // natural phase / linear phase produce the same bell
    for (int mode : { 1, 2 })
    {
        h.set ("Processing Mode", (float) mode);
        for (int i = 0; i < 20; ++i) { int64 t = 0; h.run (sine (1000, 0.0f), kBlock, t); h.pumpMessages (10); }
        const float g = gainAt (h, 1000.0);
        check (std::abs (g - 12.0f) < 0.6f, String (mode == 1 ? "Natural Phase" : "Linear Phase") + " bell = +12 dB", String (g, 2) + " dB");
        if (mode == 2)
            check (proc.getLatencySamples() == 8192 / 2 + 256 + 3 || proc.getLatencySamples() > 4000,
                   "Linear Phase reports latency", String (proc.getLatencySamples()) + " samples");
    }
    h.set ("Processing Mode", 0.0f);
    for (int i = 0; i < 4; ++i) { int64 t = 0; h.run (sine (1000, 0.0f), kBlock, t); }

    // Mid/Side: a Side-only cut must not touch a mono (mid) signal
    h.set ("Band 1 Stereo Mode", 4.0f);
    h.set ("Band 1 Gain", -20.0f);
    const float sideOnMono = gainAt (h, 1000.0);
    check (std::abs (sideOnMono) < 0.5f, "Side band does not affect a mono signal", String (sideOnMono, 2) + " dB");
    h.set ("Band 1 Stereo Mode", 0.0f);
    h.set ("Band 1 Gain", 12.0f);

    // Rage: distortion grows with the 0..100 % slider, EQ before rage
    h.set ("Band 1 Used", 0.0f);
    auto measureRage = [&] (float amount, float& peakOut)
    {
        h.set ("Rage Mode", amount >= 0.0f ? 1.0f : 0.0f);
        if (amount >= 0.0f) h.set ("Rage Amount", amount);
        int64 t = 0;
        auto y = h.run (sine (200.0, 0.3f), (int) kFs, t);
        const size_t skip = (size_t) (kFs * 0.5);
        const double fund = goertzelDb (y, skip, 200.0);
        double harm = 0.0;
        for (int k = 2; k <= 9; ++k) harm += std::pow (10.0, goertzelDb (y, skip, 200.0 * k) / 10.0);
        float pk = 0; for (size_t i = skip; i < y.size(); ++i) pk = jmax (pk, std::abs (y[i]));
        peakOut = pk;
        std::cout << "     rage " << (amount < 0 ? String ("off") : String (amount, 0) + " %") << ": THD "
                  << String (10.0 * std::log10 (harm + 1e-30) - fund, 1) << " dB, RMS " << String (rmsDb (y, skip), 1)
                  << " dBFS, peak " << String (pk, 3) << std::endl;
        return (float) (10.0 * std::log10 (harm + 1e-30) - fund);
    };
    float pk = 0.0f;
    const float thdOff = measureRage (-1.0f, pk);
    check (thdOff < -60.0f, "Rage off: clean", String (thdOff, 1) + " dB");
    float prev = -200.0f, maxPeak = 0.0f;
    bool rising = true;
    String sweep;
    for (float a : { 5.0f, 20.0f, 35.0f, 50.0f, 65.0f, 80.0f, 100.0f })
    {
        const float thd = measureRage (a, pk);
        rising = rising && thd > prev + 0.5f;
        prev = thd;
        maxPeak = jmax (maxPeak, pk);
        sweep << String (a, 0) << "%:" << String (thd, 0) << " ";
    }
    check (rising, "Rage distortion rises steadily with the slider (0..100 %)", sweep.trim());
    check (prev > -10.0f, "100 % is heavy distortion", String (prev, 1) + " dB THD");
    check (maxPeak <= 1.001f, "Rage output protected (peak <= 0 dBFS)", String (maxPeak, 3));

    // EQ still works in rage mode (EQ -> Rage): a deep low pass removes the 1 kHz tone
    h.set ("Rage Mode", 1.0f);
    h.set ("Rage Amount", 100.0f);
    const float rageNoEq = gainAt (h, 1000.0);
    addBand (h, 3, 3, 100.0f, 0.0f, 0.7071f, 7);
    const float rageWithLp = gainAt (h, 1000.0);
    check (rageWithLp < rageNoEq - 30.0f, "EQ acts inside Rage Mode (LP before distortion)",
           String (rageNoEq, 1) + " -> " + String (rageWithLp, 1) + " dB");
    h.set ("Band 3 Used", 0.0f);
    h.set ("Rage Mode", 0.0f);
    for (int i = 0; i < 20; ++i) { int64 t = 0; h.run (sine (1000, 0.0f), kBlock, t); }

    if (! deep) return;

    // dynamic EQ: -12 dB range, threshold -40 -> loud tone compressed, quiet tone untouched
    addBand (h, 1, 0, 1000.0f, 0.0f, 1.0f);
    h.set ("Band 1 Dynamic", 1.0f);
    h.set ("Band 1 Dynamic Range", -12.0f);
    h.set ("Band 1 Threshold", -40.0f);
    const float loud = gainAt (h, 1000.0, 0.5f);
    const float quiet = gainAt (h, 1000.0, 0.001f);
    check (loud < -9.0f, "Dynamic EQ reduces a loud band signal", String (loud, 2) + " dB");
    check (std::abs (quiet) < 0.5f, "Dynamic EQ leaves a quiet signal", String (quiet, 2) + " dB");

    // spectral dynamics: only the tone inside the band is reduced, another tone stays
    h.set ("Band 1 Spectral", 1.0f);
    for (int i = 0; i < 10; ++i) { int64 t = 0; h.run (sine (1000, 0.0f), kBlock, t); }
    const float specLoud = gainAt (h, 1000.0, 0.5f);
    const float specOther = gainAt (h, 5000.0, 0.5f);
    check (specLoud < -8.0f, "Spectral dynamics reduce the loud 1 kHz bin", String (specLoud, 2) + " dB");
    check (std::abs (specOther) < 1.0f, "Spectral dynamics leave 5 kHz", String (specOther, 2) + " dB");
    check (proc.getLatencySamples() >= 2048, "Spectral mode reports its latency", String (proc.getLatencySamples()));
    h.set ("Band 1 Spectral", 0.0f);
    h.set ("Band 1 Dynamic", 0.0f);

    // solo: only the region around the soloed band is audible
    h.set ("Band 1 Gain", 6.0f);
    h.set ("Band 1 Q", 4.0f);
    h.set ("Band 1 Solo", 1.0f);
    const float soloOut = gainAt (h, 100.0);
    check (soloOut < -20.0f, "Band solo removes signal far from the band", String (soloOut, 1) + " dB");
    h.set ("Band 1 Solo", 0.0f);

    // click-free switching: change processing modes, rage, levels on a running sine
    {
        int64 t = 0;
        float maxStep = 0.0f, prev = 0.0f;
        auto gen = sine (150.0, 0.4f);
        const float sineStep = 0.4f * (float) (MathConstants<double>::twoPi * 150.0 / kFs);
        bool first = true;
        auto watch = [&] (const std::vector<float>& y)
        {
            for (auto v : y) { if (! first) maxStep = jmax (maxStep, std::abs (v - prev)); prev = v; first = false; }
        };
        watch (h.run (gen, 8192, t));
        for (int mode : { 1, 2, 0, 2, 1, 0 })
        {
            h.set ("Processing Mode", (float) mode);
            for (int k = 0; k < 40; ++k) { watch (h.run (gen, kBlock, t)); h.pumpMessages (2); }
        }
        h.set ("Oversampling", 1.0f); for (int k = 0; k < 20; ++k) watch (h.run (gen, kBlock, t));
        h.set ("Oversampling", 3.0f); for (int k = 0; k < 20; ++k) watch (h.run (gen, kBlock, t));
        h.set ("Band 1 Gain", -12.0f); for (int k = 0; k < 20; ++k) watch (h.run (gen, kBlock, t));
        h.set ("Band 1 Type", 4.0f);   for (int k = 0; k < 20; ++k) watch (h.run (gen, kBlock, t));
        h.set ("Bypass", 1.0f);        for (int k = 0; k < 20; ++k) watch (h.run (gen, kBlock, t));
        h.set ("Bypass", 0.0f);        for (int k = 0; k < 20; ++k) watch (h.run (gen, kBlock, t));
        check (maxStep < sineStep * 3.0f, "No clicks when switching modes / oversampling / type / bypass",
               "max step " + String (maxStep, 4) + " vs sine step " + String (sineStep, 4));

        // Rage on/off and level switching: compare to the steepest slope of the distorted signal
        h.set ("Band 1 Used", 0.0f);
        float rageMax = 0.0f; first = true;
        auto watchR = [&] (const std::vector<float>& y)
        {
            for (auto v : y) { if (! first) rageMax = jmax (rageMax, std::abs (v - prev)); prev = v; first = false; }
        };
        h.set ("Rage Mode", 1.0f); h.set ("Rage Amount", 100.0f);
        for (int k = 0; k < 100; ++k) h.run (gen, kBlock, t);     // settle
        float steady = 0.0f; { auto y = h.run (gen, 9600, t); for (size_t i = 1; i < y.size(); ++i) steady = jmax (steady, std::abs (y[i] - y[i-1])); }
        for (float amt : { 10.0f, 100.0f, 50.0f, 0.0f, 90.0f })
        {
            h.set ("Rage Amount", amt);
            for (int k = 0; k < 30; ++k) watchR (h.run (gen, kBlock, t));
        }
        h.set ("Rage Mode", 0.0f); for (int k = 0; k < 30; ++k) watchR (h.run (gen, kBlock, t));
        h.set ("Rage Mode", 1.0f); for (int k = 0; k < 30; ++k) watchR (h.run (gen, kBlock, t));
        // switching on plays a short intentional "hit" (+80 % drive, 350 ms), so allow a slightly steeper waveform
        check (rageMax <= steady * 1.6f + 0.01f, "Rage amount / on-off switching adds no clicks",
               "max step " + String (rageMax, 3) + " vs steady max " + String (steady, 3));
        h.set ("Rage Mode", 0.0f);
    }

    proc.releaseResources();
}

// The user's workflow: create a band, switch it to "Low Cut", and the lows must go.
static void runLowCutTest (UhudshaizerAudioProcessor& proc)
{
    std::cout << "\n=== Low Cut workflow (GUI helpers) ===" << std::endl;
    Host h (proc);
    proc.setPlayConfigDetails (2, 2, kFs, kBlock);
    proc.prepareToPlay (kFs, kBlock);
    resetBands (h);

    const int b = proc.createBand (uhud::FilterType::Bell, 120.0f, 0.0f, 1.0f);
    proc.setBandParam (b, uhud::ID::type, (float) (int) uhud::FilterType::HighPass);   // "Low Cut (High Pass)"
    for (int i = 0; i < 4; ++i) { int64 t = 0; h.run (sine (100, 0.0f), kBlock, t); }
    const float low = gainAt (h, 30.0), mid = gainAt (h, 1000.0);
    check (low < -20.0f && std::abs (mid) < 0.5f, "Bell -> Low Cut @120 Hz (12 dB/oct) removes 30 Hz, keeps 1 kHz",
           String (low, 1) + " dB / " + String (mid, 2) + " dB");
    check (uhud::filterTypeNames()[(int) uhud::FilterType::HighPass].startsWith ("Low Cut"), "Type list says \"Low Cut\" for the high-pass");

    proc.deleteBand (b);
    const int c = proc.createBand (uhud::FilterType::HighPass, 40.0f, 0.0f, 0.7071f);   // double-click at the left edge
    const float sub = gainAt (h, 20.0);
    check (c >= 0 && sub < -20.0f, "Edge double-click Low Cut (40 Hz, 24 dB/oct) removes 20 Hz", String (sub, 1) + " dB");
    proc.deleteBand (c);
    proc.releaseResources();
}

// Dynamic band keyed by the external sidechain input.
static void runSidechainTest (UhudshaizerAudioProcessor& proc)
{
    std::cout << "\n=== External sidechain for Dynamic EQ ===" << std::endl;
    AudioProcessor::BusesLayout layout;
    layout.inputBuses.add (AudioChannelSet::stereo());
    layout.inputBuses.add (AudioChannelSet::stereo());
    layout.outputBuses.add (AudioChannelSet::stereo());
    check (proc.setBusesLayout (layout), "Sidechain bus can be enabled");
    proc.prepareToPlay (kFs, kBlock);
    Host h (proc);
    resetBands (h);
    addBand (h, 1, 0, 1000.0f, 0.0f, 1.0f);
    h.set ("Band 1 Dynamic", 1.0f);
    h.set ("Band 1 Dynamic Range", -12.0f);
    h.set ("Band 1 Threshold", -30.0f);
    h.set ("Band 1 External Sidechain", 1.0f);

    auto measure = [&] (float scAmp, int mode)
    {
        h.set ("Processing Mode", (float) mode);
        AudioBuffer<float> buf (4, kBlock);
        MidiBuffer midi;
        std::vector<float> out;
        int64 t = 0;
        for (int blk = 0; blk < (int) (kFs / kBlock); ++blk)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                const float x = 0.25f * (float) std::sin (MathConstants<double>::twoPi * 1000.0 * (double) (t + i) / kFs);
                const float k = scAmp * (float) std::sin (MathConstants<double>::twoPi * 1000.0 * (double) (t + i) / kFs);
                buf.setSample (0, i, x); buf.setSample (1, i, x);
                buf.setSample (2, i, k); buf.setSample (3, i, k);
            }
            t += kBlock;
            proc.processBlock (buf, midi);
            for (int i = 0; i < kBlock; ++i) out.push_back (buf.getSample (0, i));
        }
        return rmsDb (out, out.size() / 2) - 20.0f * std::log10 (0.25f / std::sqrt (2.0f));
    };

    for (int mode : { 0, 1 })
    {
        const float quietKey = measure (0.0f, mode), loudKey = measure (0.8f, mode);
        check (std::abs (quietKey) < 0.5f && loudKey < -9.0f,
               String (mode == 0 ? "Zero Latency" : "Natural Phase") + ": band ducks only when the sidechain is loud",
               "key off " + String (quietKey, 2) + " dB, key on " + String (loudKey, 2) + " dB");
    }
    h.set ("Processing Mode", 0.0f);
    h.set ("Band 1 Spectral", 1.0f);
    const float specOff = measure (0.0f, 0), specOn = measure (0.8f, 0);
    check (std::abs (specOff) < 1.0f && specOn < -8.0f, "Spectral dynamics follow the sidechain",
           "key off " + String (specOff, 2) + " dB, key on " + String (specOn, 2) + " dB");
    proc.releaseResources();
}

// Features added in 1.1: output section, dynamics modes, characters, assist helpers.
static void runFeatureTests (UhudshaizerAudioProcessor& proc)
{
    std::cout << "\n=== Output / dynamics / character features ===" << std::endl;
    Host h (proc);
    proc.setPlayConfigDetails (2, 2, kFs, kBlock);
    proc.prepareToPlay (kFs, kBlock);
    resetBands (h);
    for (int i = 0; i < 4; ++i) { int64 t = 0; h.run (sine (100, 0.0f), kBlock, t); }

    // ---- Mix ----
    addBand (h, 1, 0, 1000.0f, 12.0f, 1.0f);
    h.set ("Mix", 0.0f);
    const float mix0 = gainAt (h, 1000.0);
    h.set ("Mix", 100.0f);
    const float mix100 = gainAt (h, 1000.0);
    check (std::abs (mix0) < 0.3f && std::abs (mix100 - 12.0f) < 0.5f, "Mix 0 % = original, 100 % = processed",
           String (mix0, 2) + " / " + String (mix100, 2) + " dB");

    // ---- Delta ----
    h.set ("Band 1 Used", 0.0f);
    h.set ("Delta", 1.0f);
    const float deltaFlat = gainAt (h, 1000.0);
    h.set ("Band 1 Used", 1.0f);
    const float deltaBell = gainAt (h, 1000.0);   // +12 dB bell: delta = 3.98x - 1x = ~ +9.5 dB
    h.set ("Delta", 0.0f);
    check (deltaFlat < -50.0f && std::abs (deltaBell - 9.5f) < 1.0f, "Delta: silence when nothing changes, the difference otherwise",
           String (deltaFlat, 1) + " / " + String (deltaBell, 1) + " dB");
    h.set ("Band 1 Used", 0.0f);

    // ---- Width ----
    {
        h.set ("Stereo Width", 0.0f);
        for (int i = 0; i < 10; ++i) { int64 t = 0; h.run (sine (100, 0.0f), kBlock, t); }
        AudioBuffer<float> buf (2, kBlock);
        MidiBuffer midi;
        float maxDiff = 0.0f;
        int64 t = 0;
        for (int blk = 0; blk < 40; ++blk)
        {
            for (int i = 0; i < kBlock; ++i)
            {
                buf.setSample (0, i, 0.3f * (float) std::sin (MathConstants<double>::twoPi * 300.0 * (double) (t + i) / kFs));
                buf.setSample (1, i, 0.3f * (float) std::sin (MathConstants<double>::twoPi * 700.0 * (double) (t + i) / kFs));
            }
            t += kBlock;
            proc.processBlock (buf, midi);
            if (blk > 20)
                for (int i = 0; i < kBlock; ++i) maxDiff = jmax (maxDiff, std::abs (buf.getSample (0, i) - buf.getSample (1, i)));
        }
        check (maxDiff < 1.0e-4f, "Width 0 % makes the output mono", "max L-R " + String (maxDiff, 6));
        h.set ("Stereo Width", 100.0f);
    }

    // ---- Dynamic: ratio, below-threshold mode ----
    addBand (h, 1, 0, 1000.0f, 0.0f, 1.0f);
    h.set ("Band 1 Dynamic", 1.0f);
    h.set ("Band 1 Dynamic Range", 6.0f);
    h.set ("Band 1 Threshold", -30.0f);
    h.set ("Band 1 Trigger Below", 1.0f);
    const float belowQuiet = gainAt (h, 1000.0, 0.002f), belowLoud = gainAt (h, 1000.0, 0.5f);
    check (belowQuiet > 5.0f && std::abs (belowLoud) < 0.5f, "Trigger Below: lifts quiet parts, leaves loud ones",
           String (belowQuiet, 1) + " / " + String (belowLoud, 1) + " dB");
    h.set ("Band 1 Trigger Below", 0.0f);
    h.set ("Band 1 Dynamic Range", -12.0f);
    h.set ("Band 1 Ratio", 1.0f);
    const float ratio1 = gainAt (h, 1000.0, 0.5f);
    h.set ("Band 1 Ratio", 2.0f);
    const float ratio2 = gainAt (h, 1000.0, 0.5f);
    h.set ("Band 1 Ratio", 4.0f);
    check (std::abs (ratio1) < 0.3f && ratio2 < -3.0f, "Ratio 1:1 disables dynamics, 2:1 compresses", String (ratio1, 2) + " / " + String (ratio2, 2) + " dB");

    // ---- dynamic in Linear Phase ----
    h.set ("Processing Mode", 2.0f);
    for (int i = 0; i < 30; ++i) { int64 t = 0; h.run (sine (1000, 0.0f), kBlock, t); h.pumpMessages (5); }
    const float lpLoud = gainAt (h, 1000.0, 0.5f), lpQuiet = gainAt (h, 1000.0, 0.001f);
    check (lpLoud < -9.0f && std::abs (lpQuiet) < 0.6f, "Dynamic EQ works in Linear Phase", String (lpLoud, 1) + " / " + String (lpQuiet, 1) + " dB");
    h.set ("Processing Mode", 0.0f);
    for (int i = 0; i < 30; ++i) { int64 t = 0; h.run (sine (1000, 0.0f), kBlock, t); }

    // ---- dynamic notch: only engages when the tone is loud ----
    h.set ("Band 1 Type", 5.0f);
    h.set ("Band 1 Q", 2.0f);
    const float notchQuiet = gainAt (h, 1000.0, 0.002f), notchLoud = gainAt (h, 1000.0, 0.5f);
    check (std::abs (notchQuiet) < 1.0f && notchLoud < -15.0f, "Dynamic notch engages only on loud signal",
           String (notchQuiet, 1) + " / " + String (notchLoud, 1) + " dB");
    h.set ("Band 1 Dynamic", 0.0f);

    // ---- bell shape ----
    h.set ("Band 1 Type", 0.0f);
    h.set ("Band 1 Gain", 12.0f);
    h.set ("Band 1 Q", 1.0f);
    const float propOct = gainAt (h, 2000.0);
    h.set ("Bell Shape", 1.0f);
    const float constCentre = gainAt (h, 1000.0), constOct = gainAt (h, 2000.0);
    h.set ("Bell Shape", 0.0f);
    check (std::abs (constCentre - 12.0f) < 0.5f && constOct > propOct + 0.5f, "Constant Q bell is wider than proportional at the same Q",
           "1 oct away: " + String (propOct, 1) + " vs " + String (constOct, 1) + " dB");
    h.set ("Band 1 Used", 0.0f);

    // ---- characters: each adds its own harmonics ----
    {
        String list;
        float prevThd = -999.0f;
        bool allDistinct = true;
        for (int c = 0; c < uhud::kNumCharacters; ++c)
        {
            h.set ("Character", (float) c);
            int64 t = 0;
            auto y = h.run (sine (200.0, 0.5f), (int) kFs, t);
            const size_t skip = (size_t) (kFs * 0.5);
            const double fund = goertzelDb (y, skip, 200.0);
            double harm = 0.0;
            for (int k = 2; k <= 7; ++k) harm += std::pow (10.0, goertzelDb (y, skip, 200.0 * k) / 10.0);
            const float thd = (float) (10.0 * std::log10 (harm + 1e-30) - fund);
            if (c > 0) allDistinct = allDistinct && thd > -70.0f && std::abs (thd - prevThd) > 0.3f;
            prevThd = thd;
            list << uhud::characterNames()[c] << " " << String (thd, 0) << "  ";
        }
        h.set ("Character", 0.0f);
        check (allDistinct, "Character modes add audible, different saturation", list.trim());
    }

    // ---- Auto Gain (measured) ----
    addBand (h, 1, 0, 1000.0f, 9.0f, 1.0f);
    h.set ("Auto Gain", 1.0f);
    {
        int64 t = 0;
        for (int i = 0; i < 90; ++i) { h.run (sine (1000.0, 0.2f), 1600, t); h.pumpMessages (34); }
    }
    const float autoG = gainAt (h, 1000.0, 0.2f);
    check (std::abs (autoG) < 1.5f, "Auto Gain matches loudness (+9 dB bell -> ~0 dB)", String (autoG, 2) + " dB");
    h.set ("Auto Gain", 0.0f);
    h.set ("Band 1 Used", 0.0f);

    // ---- random rage ----
    {
        h.set ("Rage Mode", 1.0f);
        h.set ("Rage Random", 1.0f);
        std::set<int> seen;
        int64 t = 0;
        for (int i = 0; i < 12; ++i) { h.run (sine (100, 0.1f), (int) (kFs * 0.25), t); seen.insert ((int) proc.rageAmountNow.load()); }
        check (seen.size() >= 3, "Random Rage changes the amount over time", String ((int) seen.size()) + " different values");
        h.set ("Rage Random", 0.0f);
        h.set ("Rage Mode", 0.0f);
    }

    // ---- band helpers ----
    resetBands (h);
    proc.createBand (uhud::FilterType::Bell, 5000.0f, 3.0f, 1.0f);
    proc.createBand (uhud::FilterType::Bell, 100.0f, -3.0f, 1.0f);
    proc.createBand (uhud::FilterType::Bell, 900.0f, 2.0f, 1.0f);
    const int dup = proc.duplicateBand (2);
    proc.sortBandsByFrequency();
    auto bands = proc.readBandParams();
    int used = 0; bool sorted = true; float last = 0.0f;
    for (auto& b : bands) if (b.used) { ++used; sorted = sorted && b.freq >= last; last = b.freq; }
    check (dup >= 0 && used == 4 && sorted, "Duplicate + sort by frequency", String (used) + " bands, sorted=" + String (sorted ? "yes" : "no"));
    resetBands (h);

    // ---- Assist helpers ----
    {
        std::vector<float> spec ((size_t) uhud::Analyzer::kDisplayPoints);
        for (int i = 0; i < uhud::Analyzer::kDisplayPoints; ++i)
        {
            const float f = uhud::Analyzer::pointToFrequency (i);
            spec[(size_t) i] = -30.0f - 3.0f * std::log2 (f / 1000.0f) + 14.0f * std::exp (-std::pow (std::log2 (f / 2500.0f) / 0.04f, 2.0f));
        }
        const auto res = uhud::Assist::findResonances (spec, 5);
        check (! res.empty() && std::abs (std::log2 (res[0].freq / 2500.0f)) < 0.1f, "Resonance finder spots a 2.5 kHz ring",
               res.empty() ? String ("none") : String (res[0].freq, 0) + " Hz, +" + String (res[0].excessDb, 1) + " dB");
        const auto fix = uhud::Assist::fixForResonance (res.empty() ? uhud::Assist::Resonance { 2500.0f, 10.0f, -20.0f } : res[0]);
        check (fix.dynamic && fix.dynRange < 0.0f && fix.q >= 4.0f, "Fix = narrow dynamic cut");
        auto other = spec; for (auto& v : other) v -= 10.0f;
        check (uhud::Assist::profileNames().size() >= 5 && (int) uhud::Assist::profileCurve (1).size() == uhud::Analyzer::kDisplayPoints,
               "Target profiles available", String (uhud::Assist::profileNames().size()) + " profiles");
        check (! uhud::Assist::unmask (spec, other, 3).empty(), "Unmask suggests cuts where two signals overlap");
    }
    proc.releaseResources();
}

// 1.2: continuous slope, Transient / Sustain, state migration, instance band copy
static void runV12Tests()
{
    std::cout << "\n=== Continuous slope / Transient-Sustain / migration ===" << std::endl;
    UhudshaizerAudioProcessor proc;
    Host h (proc);
    proc.setPlayConfigDetails (2, 2, kFs, kBlock);
    proc.prepareToPlay (kFs, kBlock);
    resetBands (h);

    // continuous slope: attenuation two octaves below a 1 kHz low cut
    float att[3];
    const float slopes[] { 24.0f, 30.0f, 36.0f };
    for (int i = 0; i < 3; ++i)
    {
        addBand (h, 1, 4, 1000.0f, 0.0f, 0.7071f, 3);
        h.set ("Band 1 Slope", slopes[i]);
        for (int k = 0; k < 6; ++k) { int64 t = 0; h.run (sine (100, 0.0f), kBlock, t); }
        att[i] = gainAt (h, 250.0);
    }
    check (att[0] > att[1] && att[1] > att[2] && std::abs (att[1] - (att[0] + att[2]) * 0.5f) < 4.0f,
           "Continuous slope: 30 dB/oct sits between 24 and 36", String (att[0], 1) + " / " + String (att[1], 1) + " / " + String (att[2], 1) + " dB");
    const float passband = gainAt (h, 4000.0);
    check (std::abs (passband) < 0.5f, "Fractional slope keeps the passband flat", String (passband, 2) + " dB at 4 kHz");

    // fractional high cut, and the same in Linear Phase
    h.set ("Band 1 Type", 3.0f);
    h.set ("Band 1 Slope", 30.0f);
    for (int k = 0; k < 6; ++k) { int64 t = 0; h.run (sine (100, 0.0f), kBlock, t); }
    const float hc = gainAt (h, 4000.0), hcPass = gainAt (h, 250.0);
    check (hc < -50.0f && hc > -72.0f && std::abs (hcPass) < 0.5f, "High Cut 30 dB/oct", String (hc, 1) + " dB at 4 kHz, " + String (hcPass, 2) + " dB at 250 Hz");
    h.set ("Processing Mode", 2.0f);
    for (int i = 0; i < 30; ++i) { int64 t = 0; h.run (sine (1000, 0.0f), kBlock, t); h.pumpMessages (5); }
    const float hcLin = gainAt (h, 4000.0);
    check (std::abs (hcLin - hc) < 6.0f, "Linear Phase follows the fractional slope", String (hcLin, 1) + " dB");
    h.set ("Processing Mode", 0.0f);
    for (int i = 0; i < 30; ++i) { int64 t = 0; h.run (sine (1000, 0.0f), kBlock, t); }

    // Transient / Sustain
    addBand (h, 1, 0, 1000.0f, -12.0f, 1.0f);
    h.set ("Band 1 Content", 2.0f);   // Sustain
    const float susSteady = gainAt (h, 1000.0);
    h.set ("Band 1 Content", 1.0f);   // Transient
    const float trSteady = gainAt (h, 1000.0);
    check (susSteady < -10.0f && std::abs (trSteady) < 1.0f, "Sustain band acts on held notes, Transient band leaves them",
           String (susSteady, 1) + " / " + String (trSteady, 1) + " dB");
    {
        // tone bursts: the Transient band must bite at the attack and let go afterwards
        int64 t = 0;
        auto burst = [] (int64 n) { const int64 ph = n % 14400; return ph < 4800 ? 0.4f * (float) std::sin (MathConstants<double>::twoPi * 1000.0 * (double) n / kFs) : 0.0f; };
        auto y = h.run (burst, 14400 * 8, t);
        double attackIn = 0, attackOut = 0, bodyIn = 0, bodyOut = 0;
        for (int b = 2; b < 8; ++b)
            for (int i = 0; i < 4800; ++i)
            {
                const int64 n = (int64) b * 14400 + i;
                const double x = burst (n), o = y[(size_t) n];
                if (i < 240)       { attackIn += x * x; attackOut += o * o; }
                else if (i > 3000) { bodyIn += x * x; bodyOut += o * o; }
            }
        const float attackDb = (float) (10.0 * std::log10 (attackOut / attackIn)), bodyDb = (float) (10.0 * std::log10 (bodyOut / bodyIn));
        check (attackDb < -3.0f && std::abs (bodyDb) < 1.5f, "Transient band cuts the attack only", "attack " + String (attackDb, 1) + " dB, body " + String (bodyDb, 1) + " dB");
    }
    h.set ("Band 1 Content", 0.0f);

    // old state (slope stored as index 3) loads as 24 dB/oct
    {
        auto tree = proc.apvts.copyState();
        for (auto child : tree)
            if (child.getProperty ("id").toString() == "b1_slope") child.setProperty ("value", 3.0, nullptr);
        MemoryBlock mb;
        if (auto xml = tree.createXml()) AudioProcessor::copyXmlToBinary (*xml, mb);
        UhudshaizerAudioProcessor fresh;
        fresh.setStateInformation (mb.getData(), (int) mb.getSize());
        check (std::abs (fresh.readBandParams()[0].slopeDb - 24.0f) < 0.1f, "Old projects: slope index 3 -> 24 dB/oct",
               String (fresh.readBandParams()[0].slopeDb, 1));
    }

    // push all bands to another instance
    {
        UhudshaizerAudioProcessor other;
        resetBands (h);
        proc.createBand (uhud::FilterType::Bell, 300.0f, -4.0f, 2.0f);
        proc.createBand (uhud::FilterType::HighPass, 60.0f, 0.0f, 0.7071f);
        proc.copyAllBandsTo (other);
        int n = 0;
        for (auto& b : other.readBandParams()) n += b.used ? 1 : 0;
        check (n == 2 && std::abs (other.readBandParams()[0].freq - 300.0f) < 0.5f, "Instance List: push bands to another instance", String (n) + " bands");
    }
    proc.releaseResources();
}

static void runStateTest (AudioProcessor& a, AudioProcessor& b, const String& label)
{
    std::cout << "\n=== State save / restore: " << label << " ===" << std::endl;
    Host ha (a), hb (b);
    addBand (ha, 5, 1, 345.0f, -4.5f, 0.8f);
    ha.set ("Band 5 Stereo Mode", 3.0f);
    ha.set ("Rage Amount", 61.0f);
    ha.set ("Band 5 Ratio", 7.0f);
    ha.set ("Mix", 80.0f);
    ha.set ("Output Gain", -3.0f);
    ha.set ("Processing Mode", 2.0f);

    MemoryBlock mb;
    a.getStateInformation (mb);
    b.setStateInformation (mb.getData(), (int) mb.getSize());
    hb.pumpMessages (50);

    bool same = true;
    String diff;
    for (auto* pa : a.getParameters())
    {
        auto* pb = hb.find (pa->getName (100));
        if (pb == nullptr) continue;
        if (std::abs (pa->getValue() - pb->getValue()) > 1.0e-4f) { same = false; diff = pa->getName (100); break; }
    }
    check (same, "All parameters restored", diff);
    check (mb.getSize() > 100, "State blob written", String ((int) mb.getSize()) + " bytes");
}

// ---------------------------------------------------------------------------------------------
static void renderScreens (const File& outDir)
{
    std::cout << "\n=== Editor rendering ===" << std::endl;
    UhudshaizerAudioProcessor proc;
    Host h (proc);
    proc.setPlayConfigDetails (2, 2, kFs, kBlock);
    proc.prepareToPlay (kFs, kBlock);
    proc.presets.loadPreset ("Reference Look");
    h.pumpMessages (50);

    std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
    {
        // opens at ~2/3 of the screen width (bounded by 85 % of its height), not at a small fixed size
        float expect = 1.0f;
        if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay())
            expect = jlimit (0.6f, 2.5f, jmin ((float) d->userArea.getWidth() * 2.0f / 3.0f / 1280.0f, (float) d->userArea.getHeight() * 0.85f / 780.0f));
        check (std::abs (ed->getWidth() - roundToInt (1280.0f * expect)) <= 1, "Window opens at about 2/3 of the screen",
               String (ed->getWidth()) + " x " + String (ed->getHeight()));
    }
    ed->setSize (1280, 780);
    auto* editor = dynamic_cast<UhudshaizerAudioProcessorEditor*> (ed.get());

    // feed pink-ish noise + tones so the analyzer has something to show
    Random rng (42);
    float b0 = 0, b1 = 0, b2 = 0;
    auto noise = [&] (int64 t)
    {
        const float w = rng.nextFloat() * 2.0f - 1.0f;
        b0 = 0.99765f * b0 + w * 0.0990460f; b1 = 0.96300f * b1 + w * 0.2965164f; b2 = 0.57000f * b2 + w * 1.0526913f;
        return 0.12f * (b0 + b1 + b2 + w * 0.1848f)
             + 0.05f * (float) std::sin (MathConstants<double>::twoPi * 160.0 * (double) t / kFs)
             + 0.03f * (float) std::sin (MathConstants<double>::twoPi * 2400.0 * (double) t / kFs);
    };
    int64 t = 0;
    auto feed = [&] (int frames)
    {
        for (int f = 0; f < frames; ++f)
        {
            h.run (noise, 1600, t);
            h.pumpMessages (34);
            editor->advanceAnimation (1.0 / 30.0);
        }
    };

    feed (40);
    editor->getGraph().setSelectedBand (3);
    feed (5);
    auto save = [&] (const String& name)
    {
        auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 1.0f);
        auto f = outDir.getChildFile (name);
        f.deleteFile();
        FileOutputStream os (f);
        PNGImageFormat png;
        const bool ok = os.openedOk() && png.writeImageToStream (img, os);
        check (ok, "Rendered " + name);
    };
    save ("ui_normal.png");

    h.set ("Rage Mode", 1.0f);
    const float zoneAmounts[] { 20.0f, 55.0f, 90.0f };
    for (int lvl = 0; lvl < 3; ++lvl)
    {
        h.set ("Rage Amount", zoneAmounts[lvl]);
        feed (lvl == 0 ? 30 : 25);   // let the transition settle
        check (editor->getRageRenderer().getLevel() == lvl && editor->getRageRenderer().isVisible(),
               "Rage " + String (zoneAmounts[lvl], 0) + " % shows photo " + String (lvl + 1));
        save ("ui_rage_level" + String (lvl + 1) + ".png");
        const float crack = editor->getRageRenderer().getCrackAmount();
        if (lvl < 2) check (crack < 0.01f, "No broken glass below 70 %", String (crack, 2));
        else         check (crack > 0.5f, "Broken glass in the corners at " + String (zoneAmounts[lvl], 0) + " %", String (crack, 2));
    }
    // zone borders
    check (uhud::rageLevelForAmount (34.9f) == 0 && uhud::rageLevelForAmount (35.0f) == 1
           && uhud::rageLevelForAmount (69.9f) == 1 && uhud::rageLevelForAmount (70.0f) == 2, "Zones: 0-35 / 35-70 / 70-100 %");
    h.set ("Rage Mode", 0.0f);
    feed (30);
    check (! editor->getRageRenderer().isVisible(), "Rage off restores the normal interface");
    save ("ui_after_rage.png");

    // bands survive rage on/off
    int used = 0;
    for (auto& b : proc.readBandParams()) used += b.used ? 1 : 0;
    check (used == 6, "EQ bands unchanged after Rage Mode", String (used) + " bands");

    // keyboard: Ctrl+A selects all, Right arrow moves the whole group up a semitone
    {
        auto before = proc.readBandParams();
        auto& g = editor->getGraph();
        g.keyPressed (KeyPress ('a', ModifierKeys::commandModifier, 0));
        g.keyPressed (KeyPress (KeyPress::rightKey));
        auto after = proc.readBandParams();
        bool allMoved = true;
        for (int b = 0; b < uhud::kNumBands; ++b)
            if (before[(size_t) b].used)
                allMoved = allMoved && std::abs (after[(size_t) b].freq / before[(size_t) b].freq - std::exp2 (1.0f / 12.0f)) < 0.002f;
        check (allMoved, "Ctrl+A + arrow key moves the whole group by a semitone");
        g.keyPressed (KeyPress (KeyPress::leftKey));   // and back
        g.setSelectedBand (-1);
    }
    // switching a band to Low Cut picks 24 dB/oct
    {
        const int b = proc.createBand (uhud::FilterType::Bell, 150.0f, 0.0f, 1.0f);
        proc.setBandParam (b, uhud::ID::type, (float) (int) uhud::FilterType::HighPass);
        check (std::abs (proc.readBandParams()[(size_t) b].slopeDb - 24.0f) < 0.1f, "Bell -> Low Cut switches to 24 dB/oct");
        proc.deleteBand (b);
    }

    // floating panel + group selection screenshot
    editor->getGraph().setSelectedBand (2);
    feed (6);
    save ("ui_floating_panel.png");
    if (auto* fp = editor->getGraph().getFloatingPanel())
    {
        check (fp->isVisible() && fp->getWidth() <= 260 && fp->getHeight() <= 80, "Compact panel next to the point",
               String (fp->getWidth()) + " x " + String (fp->getHeight()));
        fp->showShapes (true);
        feed (1);
        save ("ui_floating_shapes.png");
        check (fp->getHeight() > 100, "Shape button opens the row of filter shapes");
        fp->showShapes (false);
    }

    // Assist panel screenshot
    editor->getGraph().setSelectedBand (-1);
    editor->getGraph().onToggleAssistPanel();
    feed (8);
    check (editor->getAssistPanel().isVisible(), "Assist panel opens");
    save ("ui_assist.png");
    editor->getGraph().onToggleAssistPanel();

    // DETECT: opens, listens to the playing audio, proposes bands, a click on the graph label applies one
    {
        auto& g = editor->getGraph();
        g.onToggleDetectPanel();
        auto& dp = editor->getDetectPanel();
        check (dp.isVisible() && dp.isListening(), "Detect opens and starts listening");
        for (int i = 0; i < 200 && dp.isListening(); ++i) feed (1);
        check (! dp.isListening(), "Detect finishes after 5 s of audio");
        const int found = (int) dp.getSuggestions().size();
        check (found > 0, "Detect proposes bands for the test signal", String (found) + " suggestions");
        feed (2);
        save ("ui_detect.png");
        if (found > 0)
        {
            int before = 0;
            for (auto& b : proc.readBandParams()) before += b.used ? 1 : 0;
            check (! g.getDetectPill (0).isEmpty(), "Detect labels are drawn on the graph");
            g.onDetectApply (0);
            int after = 0;
            for (auto& b : proc.readBandParams()) after += b.used ? 1 : 0;
            check (after == before + 1, "Clicking a Detect label adds its band", String (before) + " -> " + String (after) + " bands");
            proc.undoManager.undo();
        }
        g.onToggleDetectPanel();
        feed (2);
    }

    // ARTIST: big button opens the cards, a click applies the preset
    {
        auto& tb = editor->getTopBar();
        ignoreUnused (tb);
        tb.onArtist();
        auto& ap = editor->getArtistPanel();
        check (ap.isVisible(), "ARTIST button opens the artist presets");
        feed (2);
        save ("ui_artist.png");
        ap.applyPreset (0);
        feed (8);
        check (ap.getApplied() == 0 && proc.apvts.getRawParameterValue (uhud::ID::rageOn)->load() > 0.5f, "Clicking a card applies the artist preset");
        proc.undoManager.undo();
        tb.onArtist();
        feed (6);
    }

    // Instance List (other processors of this test are live instances)
    UhudshaizerAudioProcessor neighbour;
    editor->getGraph().onToggleInstancePanel();
    feed (8);
    save ("ui_instances.png");
    editor->getGraph().onToggleInstancePanel();
    editor->getGraph().onToggleAssistPanel();
    feed (2);
    check (editor->getAssistPanel().isVisible(), "Assist panel opens");
    save ("ui_assist.png");
    editor->getGraph().onToggleAssistPanel();

    ed.reset();
    proc.releaseResources();
}


// ---------------------------------------------------------------------------------------------
// DETECT
static std::function<float (int64)> pinkNoise (uint32 seed, float amp)
{
    auto st = std::make_shared<std::array<float, 3>>();
    auto rng = std::make_shared<Random> ((int64) seed);
    return [st, rng, amp] (int64)
    {
        auto& b = *st;
        const float w = rng->nextFloat() * 2.0f - 1.0f;
        b[0] = 0.99765f * b[0] + w * 0.0990460f; b[1] = 0.96300f * b[1] + w * 0.2965164f; b[2] = 0.57000f * b[2] + w * 1.0526913f;
        return amp * (b[0] + b[1] + b[2] + w * 0.1848f);
    };
}

static void runDetectTests()
{
    std::cout << "\n=== DETECT ===" << std::endl;
    using namespace uhud;
    const std::array<BandParams, kNumBands> none {};
    Detect::Options o;
    o.sampleRate = kFs;

    // synthetic spectra relative to the target
    auto target = Detect::targetCurve (0);
    std::vector<float> spec (target.size());
    for (size_t i = 0; i < spec.size(); ++i) spec[i] = target[i] - 60.0f;
    check (Detect::analyse (spec, none, o).empty(), "Detect: a spectrum on target gives no suggestions");

    for (size_t i = 0; i < spec.size(); ++i)
    {
        const float f = Analyzer::pointToFrequency ((int) i);
        const float d = std::log2 (f / 300.0f) / 0.5f;
        spec[i] += 9.0f * std::exp (-d * d);                                   // mud at 300 Hz
        spec[i] -= 9.0f / (1.0f + std::exp (-(std::log2 (f / 7000.0f)) * 6.0f)); // dull top
    }
    auto found = Detect::analyse (spec, none, o);
    bool mud = false, air = false;
    String list;
    for (auto& sg : found)
    {
        list << sg.name << " " << roundToInt (sg.freq) << " Hz " << String (sg.band.gain, 1) << " dB; ";
        mud = mud || (sg.kind == Detect::Kind::Excess && sg.freq > 200.0f && sg.freq < 450.0f && sg.band.gain < -2.0f);
        air = air || (sg.kind == Detect::Kind::Deficit && sg.freq > 4000.0f && sg.band.gain > 2.0f);
    }
    check (mud, "Detect finds excess (mud) at 300 Hz and proposes a cut", list);
    check (air, "Detect finds the missing top and proposes a boost");

    // more amount -> deeper cut
    o.amount = 1.0f;
    float full = 0.0f;
    for (auto& sg : Detect::analyse (spec, none, o)) if (sg.kind == Detect::Kind::Excess && sg.freq > 200.0f && sg.freq < 450.0f) full = sg.band.gain;
    o.amount = 0.3f;
    float light = 0.0f;
    for (auto& sg : Detect::analyse (spec, none, o)) if (sg.kind == Detect::Kind::Excess && sg.freq > 200.0f && sg.freq < 450.0f) light = sg.band.gain;
    check (full < light && light < 0.0f, "Detect strength scales the proposed gain", String (light, 1) + " / " + String (full, 1) + " dB");
    o.amount = 0.7f;

    // applying the suggestion removes it (the current EQ is taken into account)
    {
        std::array<BandParams, kNumBands> eq {};
        size_t n = 0;
        for (auto& sg : found) if (n < eq.size()) eq[n++] = sg.band;
        auto after = Detect::analyse (spec, eq, o);
        bool mudLeft = false;
        for (auto& sg : after) mudLeft = mudLeft || (sg.kind == Detect::Kind::Excess && sg.freq > 200.0f && sg.freq < 450.0f && sg.band.gain < -2.0f);
        String al;
        for (auto& sg : after) al << sg.name << " " << roundToInt (sg.freq) << " Hz " << String (sg.band.gain, 1) << "; ";
        check (! mudLeft && after.size() < found.size(), "Detect: applied fixes disappear from the list",
               String ((int) found.size()) + " -> " + String ((int) after.size()) + ": " + al);
    }


    // research basis: genre targets and tolerance corridor
    {
        auto pop = Detect::targetCurve (0), hiphop = Detect::targetCurve (1);
        const auto at = [] (const std::vector<float>& c, float hz) { return c[(size_t) jlimit (0, Analyzer::kDisplayPoints - 1, roundToInt (Analyzer::frequencyToPoint (hz)))]; };
        const float popSlope = (at (pop, 250.0f) - at (pop, 2000.0f)) / 3.0f;
        const bool hipLow = (at (hiphop, 45.0f) - at (hiphop, 1000.0f)) > (at (pop, 45.0f) - at (pop, 1000.0f)) + 3.0f;
        check (std::abs (popSlope - 5.0f) < 0.3f && hipLow, "Detect targets follow the LTAS study (5 dB/oct; hip-hop has more sub)",
               String (popSlope, 2) + " dB/oct");
        check (Detect::toleranceDb (1000.0f) < Detect::toleranceDb (40.0f) && Detect::toleranceDb (1000.0f) < Detect::toleranceDb (15000.0f)
               && std::abs (Detect::erbRate (1000.0f) - 15.6f) < 0.2f, "Tolerance widens at the extremes; ERB-rate scale is correct",
               String (Detect::erbRate (1000.0f), 2) + " ERB at 1 kHz");
    }

    // problems that come and go -> dynamic cut (synthetic statistics)
    {
        Analyzer::Temporal tt;
        for (float f = 50.0f; f < 17000.0f; f *= std::exp2 (1.0f / 3.0f))
        {
            tt.centreHz.push_back (f);
            tt.meanDb.push_back (-60.0f);
            tt.stdDb.push_back (f > 5600.0f && f < 9000.0f ? 8.0f : 2.0f);
        }
        tt.binHz = (float) kFs / 4096.0f;
        Detect::Options ov = o;
        ov.source = 3;
        ov.temporal = &tt;
        auto vt = Detect::targetCurve (3);
        std::vector<float> vs (vt.size());
        for (size_t i = 0; i < vs.size(); ++i) vs[i] = vt[i] - 60.0f;
        bool dyn = false;
        for (auto& sg : Detect::analyse (vs, none, ov))
            dyn = dyn || (sg.kind == Detect::Kind::Dynamic && sg.freq > 5000.0f && sg.freq < 10000.0f && sg.band.dynamic && sg.band.dynRange < -2.0f);
        for (auto& sd : tt.stdDb) sd = 2.0f;
        bool none2 = true;
        for (auto& sg : Detect::analyse (vs, none, ov)) none2 = none2 && sg.kind != Detect::Kind::Dynamic;
        check (dyn && none2, "Detect: fluctuating 6-9 kHz on a vocal -> de-esser; steady -> nothing");
    }
    // a deliberate cut is respected: no "missing" suggestion where the EQ already cuts on purpose
    {
        std::vector<float> dip (target.size());
        for (size_t i = 0; i < dip.size(); ++i)
        {
            const float f = Analyzer::pointToFrequency ((int) i);
            const float d = std::log2 (f / 500.0f) / 0.8f;
            dip[i] = target[i] - 60.0f - 10.0f * std::exp (-d * d);      // the input lacks 500 Hz...
        }
        bool before = false;
        for (auto& sg : Detect::analyse (dip, none, o)) before = before || (sg.kind == Detect::Kind::Deficit && sg.freq > 350.0f && sg.freq < 700.0f);
        std::array<BandParams, kNumBands> eq {};
        eq[0].used = true; eq[0].type = FilterType::Bell; eq[0].freq = 500.0f; eq[0].gain = -6.0f; eq[0].q = 0.8f;   // ...and the user cuts it further
        bool after = false;
        for (auto& sg : Detect::analyse (dip, eq, o)) after = after || (sg.kind == Detect::Kind::Deficit && sg.freq > 350.0f && sg.freq < 700.0f);
        check (before && ! after, "Detect respects a deliberate cut (no boost proposed against it)",
               String (before ? "found before" : "not found before") + ", " + (after ? "still proposed after" : "gone after"));
    }

    // vocal with rumble -> low cut
    {
        Detect::Options v = o;
        v.source = 3;
        auto vt = Detect::targetCurve (3);
        std::vector<float> vs (vt.size());
        for (size_t i = 0; i < vs.size(); ++i)
        {
            const float f = Analyzer::pointToFrequency ((int) i);
            vs[i] = vt[i] - 60.0f + (f < 60.0f ? 24.0f : 0.0f);
        }
        bool cut = false;
        for (auto& sg : Detect::analyse (vs, none, v))
            cut = cut || (sg.kind == Detect::Kind::Rumble && sg.band.type == FilterType::HighPass && sg.band.freq > 50.0f && sg.band.freq < 120.0f);
        check (cut, "Detect: rumble under a vocal -> Low Cut");
    }

    // real audio through the plugin: pink noise with +9 dB at 250 Hz
    {
        UhudshaizerAudioProcessor proc;
        Host h (proc);
        proc.setPlayConfigDetails (2, 2, kFs, kBlock);
        proc.prepareToPlay (kFs, kBlock);
        resetBands (h);
        IIRFilter peak;
        peak.setCoefficients (IIRCoefficients::makePeakFilter (kFs, 250.0, 1.0, Decibels::decibelsToGain (9.0)));
        auto pink = pinkNoise (7, 0.08f);
        auto src = [&] (int64 t) { const float x = pink (t); return peak.processSingleSampleRaw (x); };
        proc.analyzer.startDetect();
        int64 t = 0;
        for (int k = 0; k < 120 && proc.analyzer.getDetectSeconds (Analyzer::Pre) < 5.0; ++k)
        {
            h.run (src, 4096, t);
            h.pumpMessages (40);
        }
        const double secs = proc.analyzer.getDetectSeconds (Analyzer::Pre);
        proc.analyzer.stopDetect();
        const auto avg = proc.analyzer.getDetectAverage (Analyzer::Pre);
        Detect::Options od = o;
        od.source = 5;                      // drums target: close to the pink slope of the test noise
        auto sug = Detect::analyse (avg, proc.readBandParams(), od);
        int hit = -1;
        String l;
        for (int i = 0; i < (int) sug.size(); ++i)
        {
            l << sug[(size_t) i].name << " " << roundToInt (sug[(size_t) i].freq) << " Hz " << String (sug[(size_t) i].band.gain, 1) << "; ";
            if (sug[(size_t) i].kind == Detect::Kind::Excess && sug[(size_t) i].freq > 170.0f && sug[(size_t) i].freq < 380.0f && sug[(size_t) i].band.gain < -2.0f) hit = i;
        }
        check (secs >= 5.0 && hit >= 0, "Detect on real audio finds the +9 dB bump at 250 Hz", String (secs, 1) + " s; " + l);
        if (hit >= 0)
        {
            proc.applyBands ({ sug[(size_t) hit].band }, false);
            bool left = false;
            for (auto& sg : Detect::analyse (avg, proc.readBandParams(), od))
                left = left || (sg.kind == Detect::Kind::Excess && sg.freq > 170.0f && sg.freq < 380.0f && sg.band.gain < -2.0f);
            const float g250 = gainAt (h, 250.0);
            check (! left && g250 < -2.0f, "Applied Detect band cuts 250 Hz and leaves the list", String (g250, 1) + " dB at 250 Hz");
        }
        // dynamic settings survive applyBands (Assist "Fix" used to lose them)
        BandParams dyn;
        dyn.used = true; dyn.type = FilterType::Bell; dyn.freq = 3000.0f; dyn.q = 6.0f; dyn.dynamic = true; dyn.dynRange = -7.0f; dyn.threshold = -40.0f;
        proc.applyBands ({ dyn }, false);
        bool ok = false;
        for (auto& b : proc.readBandParams()) ok = ok || (b.used && std::abs (b.freq - 3000.0f) < 1.0f && b.dynamic && std::abs (b.dynRange + 7.0f) < 0.1f && std::abs (b.threshold + 40.0f) < 0.1f);
        check (ok, "applyBands keeps dynamic settings (Assist Fix / Detect resonance)");
        proc.releaseResources();
    }
    // real audio: steady voice-like noise with short "s" bursts at 7 kHz -> dynamic cut that only acts on the bursts
    {
        UhudshaizerAudioProcessor proc;
        Host h (proc);
        proc.setPlayConfigDetails (2, 2, kFs, kBlock);
        proc.prepareToPlay (kFs, kBlock);
        resetBands (h);
        IIRFilter bp;
        bp.setCoefficients (IIRCoefficients::makeBandPass (kFs, 7000.0, 2.0));
        auto body = pinkNoise (21, 0.06f);
        Random rng (5);
        const int period = (int) (kFs * 0.5), burst = (int) (kFs * 0.07);
        auto src = [&] (int64 t) { const float b = (int) (t % period) < burst ? bp.processSingleSampleRaw (rng.nextFloat() * 2.0f - 1.0f) * 1.6f : 0.0f; return body (t) + b; };
        proc.analyzer.startDetect();
        int64 t = 0;
        for (int k = 0; k < 120 && proc.analyzer.getDetectSeconds (Analyzer::Pre) < 5.0; ++k)
        {
            h.run (src, 4096, t);
            h.pumpMessages (40);
        }
        proc.analyzer.stopDetect();
        const auto tmp = proc.analyzer.getDetectTemporal (Analyzer::Pre);
        Detect::Options ov = o;
        ov.source = 3;
        ov.temporal = &tmp;
        const auto sug = Detect::analyse (proc.analyzer.getDetectAverage (Analyzer::Pre), proc.readBandParams(), ov);
        int hit = -1;
        String l;
        for (int i = 0; i < (int) sug.size(); ++i)
        {
            l << sug[(size_t) i].name << " " << roundToInt (sug[(size_t) i].freq) << "; ";
            if (sug[(size_t) i].kind == Detect::Kind::Dynamic && sug[(size_t) i].freq > 4500.0f && sug[(size_t) i].freq < 11000.0f) hit = i;
        }
        check (hit >= 0, "Detect on real audio: \"s\" bursts at 7 kHz -> de-esser suggestion", l);

        if (hit >= 0)
        {
            // energy around 7 kHz during the bursts and between them, before and after the suggested band
            auto measure = [&] ()
            {
                IIRFilter probe;
                probe.setCoefficients (IIRCoefficients::makeBandPass (kFs, 7000.0, 2.0));
                int64 tt = 0;
                auto out = h.run (src, period * 6, tt);
                double eb = 0, eq = 0; int nb = 0, nq = 0;
                for (size_t i = (size_t) period * 2; i < out.size(); ++i)
                {
                    const float y = probe.processSingleSampleRaw (out[i]);
                    const int ph = (int) (i % (size_t) period);
                    if (ph > burst / 4 && ph < burst) { eb += y * y; ++nb; }
                    else if (ph > burst * 2) { eq += y * y; ++nq; }
                }
                return std::pair<double, double> (10.0 * std::log10 (eb / jmax (1, nb) + 1e-20), 10.0 * std::log10 (eq / jmax (1, nq) + 1e-20));
            };
            const auto before = measure();
            proc.applyBands ({ sug[(size_t) hit].band }, false);
            const auto after = measure();
            const double burstCut = before.first - after.first, quietCut = before.second - after.second;
            check (burstCut > 2.0 && quietCut < burstCut * 0.5, "The de-esser cuts the bursts, leaves the rest",
                   "bursts -" + String (burstCut, 1) + " dB, between -" + String (quietCut, 1) + " dB (threshold "
                   + String (sug[(size_t) hit].band.threshold, 1) + " dB)");
        }
        proc.releaseResources();
    }
}

// ---------------------------------------------------------------------------------------------
// Artist presets
static void runArtistTests()
{
    std::cout << "\n=== Artist presets ===" << std::endl;
    using namespace uhud;
    UhudshaizerAudioProcessor proc;
    Host h (proc);
    proc.setPlayConfigDetails (2, 2, kFs, kBlock);
    proc.prepareToPlay (kFs, kBlock);
    resetBands (h);

    const auto& presets = Artists::all();
    check (presets.size() >= 7, "Artist presets available", String ((int) presets.size()));
    bool allOk = true;
    String bad;
    for (auto& p : presets)
    {
        Artists::apply (proc, p);
        int used = 0;
        for (auto& b : proc.readBandParams()) used += b.used ? 1 : 0;
        const bool rage = proc.apvts.getRawParameterValue (ID::rageOn)->load() > 0.5f;
        const int character = roundToInt (proc.apvts.getRawParameterValue (ID::character)->load());
        int64 t = 0;
        auto out = h.run (pinkNoise (9, 0.1f), (int) kFs, t);
        bool finite = true;
        float peak = 0.0f;
        for (auto x : out) { finite = finite && std::isfinite (x); peak = jmax (peak, std::abs (x)); }
        const bool ok = used == (int) p.bands.size() && rage == p.rage && character == p.character && finite && peak < 1.5f;
        if (! ok) { allOk = false; bad << p.name << " "; }
    }
    check (allOk, "Every artist preset loads its bands, character and Rage, output stays clean", bad);
    h.set ("Rage Mode", 0.0f);

    // the curves do what the descriptions say
    auto find = [&] (const String& n) { for (auto& p : presets) if (p.name == n) return &p; return (const Artists::Preset*) nullptr; };
    if (auto* nett = find ("Nettspend"))
    {
        Artists::apply (proc, *nett);
        h.set ("Rage Mode", 0.0f);
        const float mid = gainAt (h, 1400.0), sheen = gainAt (h, 10000.0), low = gainAt (h, 60.0);
        check (mid > 2.5f && sheen < -2.0f && low < -12.0f, "Nettspend: mids pushed, top sheen dipped, lows cut",
               String (mid, 1) + " / " + String (sheen, 1) + " / " + String (low, 1) + " dB");
    }
    if (auto* prada = find ("Pradabagshawty"))
    {
        Artists::apply (proc, *prada);
        const float mud = gainAt (h, 280.0), air = gainAt (h, 14000.0);
        check (mud < -2.0f && air > 2.5f, "Pradabagshawty: mud cut, air boosted", String (mud, 1) + " / " + String (air, 1) + " dB");
    }
    if (auto* prot = find ("Protect"))
    {
        Artists::apply (proc, *prot);
        const float warm = gainAt (h, 150.0), top = gainAt (h, 12000.0);
        check (warm > 1.0f && top < -2.0f, "Protect: warm lows, soft top", String (warm, 1) + " / " + String (top, 1) + " dB");
    }
    {
        Artists::apply (proc, presets.front());
        h.pumpMessages (300);              // the parameter tree (what undo records) is updated asynchronously
        proc.undoManager.undo();
        h.pumpMessages (100);
        int used = 0;
        for (auto& b : proc.readBandParams()) used += b.used ? 1 : 0;
        const bool rage = proc.apvts.getRawParameterValue (ID::rageOn)->load() > 0.5f;
        check (! rage && used != (int) presets.front().bands.size(), "Undo takes an artist preset back in one step");
    }
    proc.releaseResources();
}

// ---------------------------------------------------------------------------------------------
// CPU load
static double measureRealtimeFactor (Host& h, double seconds)
{
    auto pink = pinkNoise (3, 0.1f);
    int64 t = 0;
    h.run (pink, kBlock * 40, t);                     // warm-up
    const int n = (int) (seconds * kFs);
    const double t0 = Time::getMillisecondCounterHiRes();
    h.run (pink, n, t);
    const double ms = Time::getMillisecondCounterHiRes() - t0;
    return ms / (seconds * 1000.0);                   // fraction of one core in real time
}

namespace uhud::gui { extern double graphProfile[10]; extern int graphFullRepaints, graphMeterRepaints; }
static void runPerfTests (const File& outDir, bool strict)
{
    std::cout << "\n=== CPU load (fraction of one core, 48 kHz stereo) ===" << std::endl;
    UhudshaizerAudioProcessor proc;
    Host h (proc);
    proc.setPlayConfigDetails (2, 2, kFs, kBlock);
    proc.prepareToPlay (kFs, kBlock);
    resetBands (h);

    struct Case { const char* name; std::function<void()> setup; double limit; };
    auto bands8 = [&]
    {
        resetBands (h);
        const float fr[] { 40, 120, 300, 800, 2000, 4000, 8000, 14000 };
        for (int b = 0; b < 8; ++b) addBand (h, b + 1, b == 0 ? 4 : 0, fr[b], b == 0 ? 0.0f : (b % 2 ? 3.0f : -3.0f), 1.0f, 3);
    };
    std::vector<Case> cases {
        { "Bypass-ish (no bands)", [&] { resetBands (h); }, 0.02 },
        { "8 bands Zero Latency", [&] { bands8(); }, 0.04 },
        { "8 bands + 4 dynamic", [&] { bands8(); for (int b = 2; b <= 5; ++b) { h.set ("Band " + String (b) + " Dynamic", 1.0f); h.set ("Band " + String (b) + " Dynamic Range", -6.0f); } }, 0.06 },
        { "8 bands + 2 spectral", [&] { bands8(); for (int b = 3; b <= 4; ++b) { h.set ("Band " + String (b) + " Dynamic", 1.0f); h.set ("Band " + String (b) + " Spectral", 1.0f); h.set ("Band " + String (b) + " Dynamic Range", -6.0f); } }, 0.10 },
        { "8 bands Natural Phase", [&] { bands8(); h.set ("Processing Mode", 1.0f); }, 0.08 },
        { "8 bands Linear Phase", [&] { bands8(); h.set ("Processing Mode", 2.0f); for (int i = 0; i < 40; ++i) { int64 t = 0; h.run (sine (100, 0.0f), kBlock, t); h.pumpMessages (5); } }, 0.12 },
        { "24 bands Zero Latency", [&] { resetBands (h); for (int b = 1; b <= 24; ++b) addBand (h, b, 0, 30.0f * std::pow (600.0f, (b - 1) / 23.0f), b % 2 ? 2.0f : -2.0f, 2.0f); }, 0.10 },
        { "Rage 100 % + Tube", [&] { bands8(); h.set ("Processing Mode", 0.0f); h.set ("Rage Mode", 1.0f); h.set ("Rage Amount", 100.0f); h.set ("Character", 3.0f); }, 0.10 },
    };
    String report;
    for (auto& c : cases)
    {
        c.setup();
        const double rf = measureRealtimeFactor (h, 3.0);
        report << c.name << ": " << String (rf * 100.0, 2) << " %\n";
        if (strict) check (rf < c.limit, String ("CPU ") + c.name, String (rf * 100.0, 2) + " % of a core (limit " + String (c.limit * 100.0, 0) + " %)");
        else std::cout << "     " << c.name << ": " << String (rf * 100.0, 2) << " %" << std::endl;
    }
    h.set ("Rage Mode", 0.0f);
    h.set ("Character", 0.0f);

    // GUI: time per frame of the whole editor
    std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
    ed->setSize (1280, 780);
    auto* editor = dynamic_cast<UhudshaizerAudioProcessorEditor*> (ed.get());
    auto pink = pinkNoise (11, 0.1f);
    int64 t = 0;
    for (int i = 0; i < 20; ++i) { h.run (pink, 1600, t); h.pumpMessages (34); editor->advanceAnimation (1.0 / 30.0); }
    Image img (Image::ARGB, 1280, 780, true);
    auto frameMs = [&] (int frames)
    {
        double total = 0.0;
        for (int i = 0; i < frames; ++i)
        {
            h.run (pink, 1600, t);
            h.pumpMessages (1);
            editor->advanceAnimation (1.0 / 30.0);
            const double t0 = Time::getMillisecondCounterHiRes();
            Graphics g (img);
            ed->paintEntireComponent (g, true);
            total += Time::getMillisecondCounterHiRes() - t0;
        }
        return total / frames;
    };
    std::fill (uhud::gui::graphProfile, uhud::gui::graphProfile + 10, 0.0);
    const double normal = frameMs (30);
    if (! strict)
    {
        std::cout << "       full frame again: " << String (frameMs (30), 2) << " ms" << std::endl;
        {
            auto* mv = ed->getChildComponent (0);
            Image mi (Image::RGB, 1280, 780, false);
            double tot = 0;
            for (int k = 0; k < 20; ++k)
            {
                const double t0 = Time::getMillisecondCounterHiRes();
                Graphics g (mi);
                mv->paintEntireComponent (g, true);
                tot += Time::getMillisecondCounterHiRes() - t0;
            }
            std::cout << "       main view (RGB target): " << String (tot / 20.0, 2) << " ms, transform " << (mv->isTransformed() ? "yes" : "no") << std::endl;
        }
        std::fill (uhud::gui::graphProfile, uhud::gui::graphProfile + 10, 0.0);
        frameMs (30);
        const char* stages[] { "grid", "spectrum", "overlays", "curves", "nodes", "labels", "piano", "meter+info", "background" };
        for (int i = 0; i < 9; ++i) std::cout << "       graph " << stages[i] << ": " << String (uhud::gui::graphProfile[i] / 30.0, 2) << " ms" << std::endl;
        // per component, to see where the time goes
        auto* mainView = ed->getChildComponent (0);
        for (int i = 0; mainView != nullptr && i < mainView->getNumChildComponents(); ++i)
        {
            auto* c = mainView->getChildComponent (i);
            if (! c->isVisible() || c->getWidth() <= 0) continue;
            Image ci (Image::ARGB, c->getWidth(), c->getHeight(), true);
            double tot = 0.0;
            for (int k = 0; k < 20; ++k)
            {
                h.run (pink, 1600, t);
                h.pumpMessages (1);
                editor->advanceAnimation (1.0 / 30.0);
                const double t0 = Time::getMillisecondCounterHiRes();
                Graphics g (ci);
                c->paintEntireComponent (g, true);
                tot += Time::getMillisecondCounterHiRes() - t0;
            }
            std::cout << "       " << typeid (*c).name() << " " << c->getWidth() << "x" << c->getHeight() << ": " << String (tot / 20.0, 2) << " ms" << std::endl;
        }
    }
    h.set ("Rage Mode", 1.0f); h.set ("Rage Amount", 90.0f);
    for (int i = 0; i < 10; ++i) { h.pumpMessages (34); editor->advanceAnimation (1.0 / 30.0); }
    const double rage = frameMs (30);
    h.set ("Rage Mode", 0.0f);
    report << "GUI frame: " << String (normal, 2) << " ms, Rage: " << String (rage, 2) << " ms\n";
    if (! strict) std::cout << "     GUI frame " << String (normal, 2) << " ms, Rage " << String (rage, 2) << " ms" << std::endl;

    double fullGraphMs = 0.0;
    {
        auto& gr = editor->getGraph();
        Image gi (Image::RGB, gr.getWidth(), gr.getHeight(), false);
        std::vector<double> v;
        for (int k = 0; k < 15; ++k)
        {
            h.run (pink, 1600, t);
            h.pumpMessages (1);
            const double t0 = Time::getMillisecondCounterHiRes();
            Graphics g (gi);
            gr.paintEntireComponent (g, true);
            v.push_back (Time::getMillisecondCounterHiRes() - t0);
        }
        std::sort (v.begin(), v.end());
        fullGraphMs = v[v.size() / 2];
        report << "Graph frame (median): " << String (fullGraphMs, 2) << " ms\n";
        if (strict) check (fullGraphMs < 20.0, "Graph frame, software renderer (median)", String (fullGraphMs, 2) + " ms");
    }
    {
        // Rage Mode graph frame (photo + effects), after the activation burst
        h.set ("Rage Mode", 1.0f); h.set ("Rage Amount", 90.0f);
        for (int i = 0; i < 60; ++i) { h.run (pink, 1600, t); h.pumpMessages (34); editor->advanceAnimation (1.0 / 30.0); }
        auto& gr = editor->getGraph();
        Image gi (Image::RGB, gr.getWidth(), gr.getHeight(), false);
        std::vector<double> v;
        for (int k = 0; k < 15; ++k)
        {
            h.run (pink, 1600, t);
            h.pumpMessages (1);
            editor->advanceAnimation (1.0 / 30.0);
            const double t0 = Time::getMillisecondCounterHiRes();
            Graphics g (gi);
            gr.paintEntireComponent (g, true);
            v.push_back (Time::getMillisecondCounterHiRes() - t0);
        }
        std::sort (v.begin(), v.end());
        report << "Rage graph frame (median): " << String (v[v.size() / 2], 2) << " ms\n";
        if (strict) check (v[v.size() / 2] < 25.0, "Rage graph frame, software renderer (median)", String (v[v.size() / 2], 2) + " ms");
        else std::cout << "     Rage graph frame (median) " << String (v[v.size() / 2], 2) << " ms" << std::endl;
        h.set ("Rage Mode", 0.0f);
        for (int i = 0; i < 20; ++i) { h.pumpMessages (34); editor->advanceAnimation (1.0 / 30.0); }
    }
   #if JUCE_LINUX || JUCE_MAC
    // real load with the window on screen: message thread + audio, measured as process CPU time
    {
        auto cpuNow = []
        {
            rusage u {};
            getrusage (RUSAGE_SELF, &u);
            return (double) u.ru_utime.tv_sec + u.ru_utime.tv_usec * 1.0e-6 + (double) u.ru_stime.tv_sec + u.ru_stime.tv_usec * 1.0e-6;
        };
        // (no window manager here, so the editor is not put on screen: the message-thread work is measured
        //  directly and every repaint the graph asks for is charged with the measured cost of a full frame)
        auto measure = [&] (bool playing, double seconds)
        {
            uhud::gui::graphFullRepaints = uhud::gui::graphMeterRepaints = 0;
            const double w0 = Time::getMillisecondCounterHiRes(), c0 = cpuNow();
            while (Time::getMillisecondCounterHiRes() - w0 < seconds * 1000.0)
            {
                if (playing) h.run (pink, (int) (kFs * 0.02), t);       // 20 ms of audio per 20 ms of time
                h.pumpMessages (20);
            }
            const double wall = (Time::getMillisecondCounterHiRes() - w0) * 0.001;
            const double paintSec = (uhud::gui::graphFullRepaints * fullGraphMs + uhud::gui::graphMeterRepaints * 0.1) * 0.001;
            std::cout << "       " << (playing ? "playing" : "idle") << ": " << String (uhud::gui::graphFullRepaints / wall, 1)
                      << " graph repaints/s, timers+audio " << String ((cpuNow() - c0) / wall * 100.0, 1) << " %" << std::endl;
            return (cpuNow() - c0 + paintSec) / wall;
        };
        measure (true, 1.0);
        const double playing = measure (true, 4.0);
        for (int i = 0; i < 60; ++i) h.pumpMessages (20);          // let meters fall
        std::fill (std::begin (uhud::prof::slots), std::end (uhud::prof::slots), 0.0);
        const double idle = measure (false, 4.0);
        const double timerShare = (uhud::prof::slots[0] + uhud::prof::slots[4] + uhud::prof::slots[5]) / 4000.0;
        if (strict)
        {
            check (uhud::gui::graphFullRepaints == 0, "No audio: the graph is not redrawn at all", String (uhud::gui::graphFullRepaints) + " repaints in 4 s");
            check (timerShare < 0.015, "No audio: plugin timers use almost no CPU", String (timerShare * 100.0, 2) + " % of one core");
        }
        h.set ("Rage Mode", 1.0f); h.set ("Rage Amount", 90.0f);
        measure (true, 2.0);                                         // let the activation burst calm down
        const double ragePlaying = measure (true, 4.0);
        h.set ("Rage Mode", 0.0f);
        report << "Window open, playing: " << String (playing * 100.0, 1) << " %; idle: " << String (idle * 100.0, 1)
               << " %; Rage playing: " << String (ragePlaying * 100.0, 1) << " %\n";
        if (strict)
        {
            check (playing < 0.60, "Window open while playing (audio + software rendering, 2-core test machine)", String (playing * 100.0, 1) + " % of one core");
            check (ragePlaying < 0.90, "Rage Mode on screen while playing", String (ragePlaying * 100.0, 1) + " % of one core");
        }
        else
            std::cout << "     Window open, playing " << String (playing * 100.0, 1) << " %, idle " << String (idle * 100.0, 1)
                      << " %, Rage playing " << String (ragePlaying * 100.0, 1) << " %" << std::endl;
    }
   #endif
    outDir.getChildFile ("perf.txt").replaceWithText (report);
    ed.reset();
    proc.releaseResources();
}

// ---------------------------------------------------------------------------------------------
int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI init;
    const File outDir = argc > 1 ? File (argv[1]) : File::getCurrentWorkingDirectory();
    gReference = std::make_unique<UhudshaizerAudioProcessor>();
    if (argc > 2 && String (argv[2]) == "--perf")
    {
        runPerfTests (outDir, false);
        gReference.reset();
        return 0;
    }
    if (argc > 2 && String (argv[2]) == "--idle")
    {
        // window open, no audio, for profiling the idle load
        UhudshaizerAudioProcessor proc;
        proc.setPlayConfigDetails (2, 2, kFs, kBlock);
        proc.prepareToPlay (kFs, kBlock);
        std::unique_ptr<AudioProcessorEditor> ed (proc.createEditor());
        ed->setSize (1280, 780);
        MessageManager::getInstance()->runDispatchLoopUntil (2000);
        std::fill (std::begin (uhud::prof::slots), std::end (uhud::prof::slots), 0.0);
        std::fill (std::begin (uhud::prof::calls), std::end (uhud::prof::calls), 0);
        MessageManager::getInstance()->runDispatchLoopUntil (6000);
        const char* names[] { "editor timer (total)", "graph.refresh", "bottomBar.refresh", "syncFromProcessor", "processor timer", "analyzer timer", "rage tick" };
        for (int i = 0; i < 7; ++i)
            std::cout << names[i] << ": " << String (uhud::prof::slots[i] / 6000.0 * 100.0, 2) << " % (" << uhud::prof::calls[i] << " calls, "
                      << String (uhud::prof::slots[i] / jmax (1, uhud::prof::calls[i]), 3) << " ms each)" << std::endl;
        ed.reset();
        gReference.reset();
        return 0;
    }
    if (argc > 2 && String (argv[2]) == "--detect")
    {
        runDetectTests();
        runArtistTests();
        gReference.reset();
        return 0;
    }

    {
        UhudshaizerAudioProcessor a, b;
        runDspSuite (a, "in-process", true);
        runStateTest (a, b, "in-process");
    }
    {
        UhudshaizerAudioProcessor lc, scp;
        runLowCutTest (lc);
        runSidechainTest (scp);
        UhudshaizerAudioProcessor ft;
        runFeatureTests (ft);
        runV12Tests();
        runDetectTests();
        runArtistTests();
    }

    // ---- the real VST3 binary ----
    {
        VST3PluginFormat format;
        OwnedArray<PluginDescription> types;
        format.findAllTypesForFile (types, UHUD_VST3_PATH);
        check (! types.isEmpty(), "VST3 binary scanned", UHUD_VST3_PATH);
        if (! types.isEmpty())
        {
            std::cout << "     " << types[0]->name << " by " << types[0]->manufacturerName << ", "
                      << types[0]->numInputChannels << " in / " << types[0]->numOutputChannels << " out" << std::endl;
            String err;
            auto plugA = format.createInstanceFromDescription (*types[0], kFs, kBlock, err);
            auto plugB = format.createInstanceFromDescription (*types[0], kFs, kBlock, err);
            check (plugA != nullptr && plugB != nullptr, "VST3 instances created", err);
            if (plugA != nullptr && plugB != nullptr)
            {
                runDspSuite (*plugA, "VST3 binary", false);
                runStateTest (*plugA, *plugB, "VST3 binary");
            }
        }
    }

    renderScreens (outDir);
    // on shared CI machines timing varies a lot: there the load figures are reported, not enforced
    runPerfTests (outDir, SystemStats::getEnvironmentVariable ("UHUD_PERF_REPORT_ONLY", {}) != "1");

    gReference.reset();
    std::cout << "\n" << passes << " passed, " << failures << " failed" << std::endl;
    return failures == 0 ? 0 : 1;
}
