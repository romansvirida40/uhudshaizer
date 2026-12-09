// Uhudshaizer test host.
//  1. In-process tests of the processor (DSP behaviour, latency, state, click-free switching)
//  2. Loads the BUILT VST3 binary through JUCE's VST3 host and repeats the core checks on it
//  3. Renders the editor (normal + 3 Rage levels) to PNG files for visual inspection
//
// Usage: UhudshaizerTests [outputDirForScreenshots]

#include <JuceHeader.h>
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"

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
    h.set (pre + "Slope", (float) slope);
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

    // Rage: three distinct distortion amounts, EQ before rage
    h.set ("Band 1 Used", 0.0f);
    float thd[4];
    float peaks[4];
    for (int lvl = -1; lvl < 3; ++lvl)
    {
        h.set ("Rage Mode", lvl >= 0 ? 1.0f : 0.0f);
        if (lvl >= 0) h.set ("Rage Level", (float) lvl);
        int64 t = 0;
        auto y = h.run (sine (200.0, 0.3f), (int) kFs, t);
        const size_t skip = (size_t) (kFs * 0.5);
        const double fund = goertzelDb (y, skip, 200.0);
        double harm = 0.0;
        for (int k = 2; k <= 9; ++k) harm += std::pow (10.0, goertzelDb (y, skip, 200.0 * k) / 10.0);
        thd[lvl + 1] = (float) (10.0 * std::log10 (harm + 1e-30) - fund);
        float pk = 0; for (size_t i = skip; i < y.size(); ++i) pk = jmax (pk, std::abs (y[i]));
        peaks[lvl + 1] = pk;
        std::cout << "     rage " << lvl << ": THD " << String (thd[lvl + 1], 1) << " dB, RMS " << String (rmsDb (y, skip), 1)
                  << " dBFS, peak " << String (pk, 3) << std::endl;
    }
    check (thd[0] < -60.0f, "Rage off: clean", String (thd[0], 1) + " dB");
    check (thd[1] > thd[0] + 10.0f && thd[2] > thd[1] + 3.0f && thd[3] > thd[2] + 3.0f,
           "Rage levels give increasing distortion (СЛАБО < СРЕДНЕ < СО ВСЕЙ СИЛЫ)",
           String (thd[1], 1) + " / " + String (thd[2], 1) + " / " + String (thd[3], 1) + " dB");
    check (peaks[3] <= 1.001f, "Rage output protected (peak <= 0 dBFS)", String (peaks[3], 3));

    // EQ still works in rage mode (EQ -> Rage): a deep low pass removes the 1 kHz tone
    h.set ("Rage Mode", 1.0f);
    h.set ("Rage Level", 2.0f);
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
        h.set ("Rage Mode", 1.0f); h.set ("Rage Level", 2.0f);
        for (int k = 0; k < 100; ++k) h.run (gen, kBlock, t);     // settle
        float steady = 0.0f; { auto y = h.run (gen, 9600, t); for (size_t i = 1; i < y.size(); ++i) steady = jmax (steady, std::abs (y[i] - y[i-1])); }
        for (int lvl : { 0, 2, 1, 0, 2 })
        {
            h.set ("Rage Level", (float) lvl);
            for (int k = 0; k < 30; ++k) watchR (h.run (gen, kBlock, t));
        }
        h.set ("Rage Mode", 0.0f); for (int k = 0; k < 30; ++k) watchR (h.run (gen, kBlock, t));
        h.set ("Rage Mode", 1.0f); for (int k = 0; k < 30; ++k) watchR (h.run (gen, kBlock, t));
        check (rageMax <= steady * 1.25f + 0.01f, "Rage level / on-off switching adds no clicks",
               "max step " + String (rageMax, 3) + " vs steady max " + String (steady, 3));
        h.set ("Rage Mode", 0.0f);
    }

    proc.releaseResources();
}

static void runStateTest (AudioProcessor& a, AudioProcessor& b, const String& label)
{
    std::cout << "\n=== State save / restore: " << label << " ===" << std::endl;
    Host ha (a), hb (b);
    addBand (ha, 5, 1, 345.0f, -4.5f, 0.8f);
    ha.set ("Band 5 Stereo Mode", 3.0f);
    ha.set ("Rage Level", 1.0f);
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
    for (int lvl = 0; lvl < 3; ++lvl)
    {
        h.set ("Rage Level", (float) lvl);
        feed (lvl == 0 ? 30 : 25);   // let the transition settle
        check (editor->getRageRenderer().getLevel() == lvl && editor->getRageRenderer().isVisible(), "Rage photo for level " + String (lvl + 1));
        save ("ui_rage_level" + String (lvl + 1) + ".png");
    }
    h.set ("Rage Level", 2.0f);
    h.set ("Rage Mode", 0.0f);
    feed (30);
    check (! editor->getRageRenderer().isVisible(), "Rage off restores the normal interface");
    save ("ui_after_rage.png");

    // bands survive rage on/off
    int used = 0;
    for (auto& b : proc.readBandParams()) used += b.used ? 1 : 0;
    check (used == 6, "EQ bands unchanged after Rage Mode", String (used) + " bands");

    ed.reset();
    proc.releaseResources();
}

// ---------------------------------------------------------------------------------------------
int main (int argc, char* argv[])
{
    ScopedJuceInitialiser_GUI init;
    const File outDir = argc > 1 ? File (argv[1]) : File::getCurrentWorkingDirectory();
    gReference = std::make_unique<UhudshaizerAudioProcessor>();

    {
        UhudshaizerAudioProcessor a, b;
        runDspSuite (a, "in-process", true);
        runStateTest (a, b, "in-process");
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

    gReference.reset();
    std::cout << "\n" << passes << " passed, " << failures << " failed" << std::endl;
    return failures == 0 ? 0 : 1;
}
