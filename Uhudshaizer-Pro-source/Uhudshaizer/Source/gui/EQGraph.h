#pragma once

#include "LookAndFeel.h"
#include "RageVisuals.h"
#include "../PluginProcessor.h"

namespace uhud::gui
{
    // The central work area: frequency grid, analyzer, band curves, interactive nodes,
    // EQ Sketch, Spectrum Grab, EQ Match / instance overlays, collision detection, piano,
    // output meter and the Rage Mode photo layer.
    class EQGraph : public juce::Component,
                    public juce::SettableTooltipClient
    {
    public:
        enum class Tool { Normal, Sketch, Grab };

        EQGraph (UhudshaizerAudioProcessor&, RageRenderer&);
        ~EQGraph() override;

        void paint (juce::Graphics&) override;
        void resized() override;

        void mouseMove (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        bool keyPressed (const juce::KeyPress&) override;

        // Called by the editor at frame rate.
        void refresh();

        int getSelectedBand() const noexcept { return selectedBand; }
        void setSelectedBand (int b);
        std::function<void (int)> onSelectionChanged;
        std::function<void()> onToggleMatchPanel, onToggleInstancePanel;

        void setTool (Tool t);
        Tool getTool() const noexcept { return tool; }

        void setOverlayInstance (int id) { overlayInstance = id; repaint(); }
        int getOverlayInstance() const noexcept { return overlayInstance; }
        void setShowMatch (bool b) { showMatch = b; repaint(); }

        float getRangeDb() const noexcept { return rangeDb; }
        void setRangeDb (float r);

        void showBandMenu (int band);
        static juce::String noteName (float hz);
        float getOutputDb() const noexcept { return juce::jmax (meterL, meterR); }

    private:
        // geometry
        juce::Rectangle<float> plot, pianoArea, meterArea;
        float freqToX (float f) const noexcept;
        float xToFreq (float x) const noexcept;
        float gainToY (float db) const noexcept;
        float yToGain (float y) const noexcept;
        float specToY (float db) const noexcept;
        float meterToY (float db) const noexcept;
        juce::Point<float> nodePosition (const BandParams& p) const noexcept;
        static float qToDisplayDb (float q) noexcept { return 6.0f * std::log2 (q / 0.70710678f); }
        static float displayDbToQ (float db) noexcept { return 0.70710678f * std::exp2 (db / 6.0f); }
        int hitTestNode (juce::Point<float> p) const;

        void paintGrid (juce::Graphics&);
        void paintSpectrum (juce::Graphics&);
        void paintOverlays (juce::Graphics&);
        void paintCurves (juce::Graphics&);
        void paintNodes (juce::Graphics&);
        void paintLabels (juce::Graphics&);
        void paintPiano (juce::Graphics&);
        void paintMeter (juce::Graphics&);
        void paintInfo (juce::Graphics&);
        juce::Path spectrumPath (const std::vector<float>& db, bool closed) const;

        void setParam (int band, const char* suffix, float value);
        void beginGestures (int band);
        void endGestures (int band);
        void finishSketch();
        void createBandAt (juce::Point<float> p);

        UhudshaizerAudioProcessor& processor;
        RageRenderer& rage;

        std::array<BandParams, kNumBands> bands {};
        std::array<float, kNumBands> dynGain {};
        CurveCalculator staticCalc, dynamicCalc;
        std::array<juce::Path, kNumBands> bandPaths, bandFills, rangePaths;
        juce::Path totalPath, totalFill;
        std::vector<Analyzer::Peak> peaks;

        int selectedBand = -1, hoverBand = -1, dragBand = -1;
        enum class DragMode { None, Node, NodeQ, Sketch } dragMode = DragMode::None;
        juce::Point<float> dragStart;
        float dragStartFreq = 0, dragStartGain = 0, dragStartQ = 1;
        std::vector<juce::Point<float>> sketch;
        juce::Point<float> mousePos { -100, -100 };
        bool mouseInside = false;

        Tool tool = Tool::Normal;
        float rangeDb = 12.0f;
        float viewMinHz = 20.0f, viewMaxHz = 20000.0f;
        int overlayInstance = -1;
        bool showMatch = false;
        float meterL = 0.0f, meterR = 0.0f, meterHoldL = -100.0f, meterHoldR = -100.0f;

        juce::TextButton sketchButton { "Sketch" }, grabButton { "Grab" }, matchButton { "Match" },
                         instancesButton { "Instances" }, freezeButton { "Freeze" };
        juce::ComboBox rangeBox;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EQGraph)
    };
}
