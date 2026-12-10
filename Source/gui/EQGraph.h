#pragma once

#include "LookAndFeel.h"
#include "RageVisuals.h"
#include "FloatingBandPanel.h"
#include "../PluginProcessor.h"
#include "../core/Detect.h"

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
        std::function<void()> onToggleMatchPanel, onToggleInstancePanel, onToggleAssistPanel, onToggleDetectPanel;
        std::function<void (int)> onDetectApply, onDetectHover;

        // selection queries (group editing from the panels)
        bool isSelected (int b) const noexcept { return juce::isPositiveAndBelow (b, kNumBands) && (selected[(size_t) b] || b == selectedBand); }
        int getSelectionCount() const noexcept { return countSelected(); }
        bool isDragging() const noexcept { return dragMode != DragMode::None; }
        void setResonances (std::vector<Analyzer::Peak> r) { resonances = std::move (r); }
        void setPanelButtonStates (bool match, bool assist, bool instances, bool detect = false);
        void setDetectSuggestions (std::vector<Detect::Suggestion> list, int highlighted);
        int getDetectPillAt (juce::Point<float> p) const;
        juce::Rectangle<float> getDetectPill (int index) const { return juce::isPositiveAndBelow (index, (int) detectPills.size()) ? detectPills[(size_t) index] : juce::Rectangle<float>(); }
        FloatingBandPanel* getFloatingPanel() noexcept { return floating.get(); }
        void setOnUserTyped (std::function<void()> f) { if (floating != nullptr) floating->onUserTyped = std::move (f); }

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
        void paintCurveLayer (juce::Graphics&);

        // render caches: static background/grid/labels and the EQ curves (rebuilt only when they change)
        juce::Image staticLayer, curveLayer;
        std::vector<float> staticKey, bandKey;
        bool curvesDirty = true;
        int curveLayerSelected = -2;
        juce::Rectangle<int> curveContent;      // part of the curve layer that has pixels
        juce::Path specPreFill, specPreLine, specPostFill, specPostLine, specSideLine;
        juce::uint32 specPathsFrame = 0xffffffff;
        std::vector<float> specPathsKey;
        juce::uint32 lastAnalyzerFrame = 0;
        float paintedMeter[4] { -200.0f, -200.0f, -200.0f, -200.0f };
        void ensureStaticLayer();
        void rebuildCurves (double fs, bool analog);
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
        enum class DragMode { None, Node, NodeQ, Sketch, Marquee, OtherNode } dragMode = DragMode::None;

        // multi-selection (groups)
        std::array<bool, kNumBands> selected {};
        std::array<float, kNumBands> startFreq {}, startGain {}, startQ {};
        int countSelected() const noexcept;
        void selectOnly (int b);
        void toggleSelected (int b);
        void deleteSelected();
        juce::Point<float> marqueeStart;
        juce::Rectangle<float> marquee;
        bool marqueeAdditive = false, altClickPending = false, movedSinceDown = false;

        // other instance (Instance List editing)
        UhudshaizerAudioProcessor* getOverlayProcessor() const;
        int hitTestOther (juce::Point<float> p) const;
        std::array<BandParams, kNumBands> otherBands {};
        bool otherValid = false;
        int otherDragBand = -1;
        float otherStartFreq = 0, otherStartGain = 0;
        juce::Path otherCurve;

        // Pro-Q 4 style editor next to the selected node
        std::unique_ptr<FloatingBandPanel> floating;
        void positionFloating();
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

        juce::TextButton editButton { "Edit" }, sketchButton { "Sketch" }, grabButton { "Grab" },
                         matchButton { "Match" }, assistButton { "Assist" }, instancesButton { "Instances" },
                         freezeButton { "Freeze" }, detectButton { "Detect" };
        // DETECT suggestions drawn on the graph
        std::vector<Detect::Suggestion> detect;
        CurveCalculator detectCalc;
        int detectHighlight = -1, detectHover = -1;
        std::vector<juce::Rectangle<float>> detectPills;
        void layoutDetectPills();
        void paintDetectRegions (juce::Graphics&);
        void paintDetect (juce::Graphics&);
        std::vector<Analyzer::Peak> resonances;
        int hoverPeak = -1;
        void nudgeSelection (float semitones, float gainDb);
        juce::ComboBox rangeBox;

        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (EQGraph)
    };
}
