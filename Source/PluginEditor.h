#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

// Draws the wavetable frame an oscillator is currently set to (table + position).
class WaveView : public juce::Component, private juce::Timer {
public:
  WaveView(juce::AudioProcessorValueTreeState& s, const char* tableId, const char* posId);
  ~WaveView() override { stopTimer(); }
  void paint(juce::Graphics&) override;

private:
  void timerCallback() override;
  std::atomic<float>* tableParam = nullptr;
  std::atomic<float>* posParam = nullptr;
  int lastTable = -1;
  float lastPos = -1.f;
};

// Shows the granular sample's waveform, the grain position (and spray range), and a Load button.
class GrainView : public juce::Component, private juce::Timer {
public:
  explicit GrainView(WavecrestProcessor& p);
  ~GrainView() override { stopTimer(); }
  void paint(juce::Graphics&) override;
  void resized() override;

private:
  void timerCallback() override;
  void chooseFile();
  WavecrestProcessor& proc;
  juce::TextButton loadButton{"Load Sample..."};
  std::unique_ptr<juce::FileChooser> chooser;
  std::shared_ptr<const rev::GranSample> shown;
  std::atomic<float>* posParam = nullptr;
  std::atomic<float>* sprayParam = nullptr;
  float lastPos = -1.f, lastSpray = -1.f;
};

// Auto-generated editor: one panel per parameter group, built from the parameter table.
class WavecrestEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget {
public:
  explicit WavecrestEditor(WavecrestProcessor&);
  ~WavecrestEditor() override;
  void paint(juce::Graphics&) override;
  void resized() override;
  bool isInterestedInFileDrag(const juce::StringArray& files) override;
  void filesDropped(const juce::StringArray& files, int x, int y) override;

private:
  struct Cell : juce::Component {
    juce::Label label;
    std::unique_ptr<juce::Slider> slider;
    std::unique_ptr<juce::ComboBox> combo;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> sliderAtt;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> comboAtt;
    void resized() override;
  };

  struct Panel : juce::Component {
    juce::String title;
    int cols = 1, cellW = 84, cellH = 92;
    static constexpr int header = 24, pad = 8;
    int viewH = 0;
    juce::OwnedArray<Cell> cells;
    std::unique_ptr<juce::Component> view;
    int rows() const { return (cells.size() + cols - 1) / cols; }
    int naturalWidth() const { return cols * cellW + pad * 2; }
    int naturalHeight() const { return header + (view ? viewH : 0) + rows() * cellH + pad; }
    void paint(juce::Graphics&) override;
    void resized() override;
  };

  struct Content : juce::Component {
    juce::OwnedArray<Panel> panels;
    void layoutFor(int width);
    void resized() override {}
  };

  WavecrestProcessor& proc;
  juce::LookAndFeel_V4 laf;
  Content content;
  juce::Viewport viewport;
  juce::MidiKeyboardComponent keyboard;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WavecrestEditor)
};
