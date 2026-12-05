#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include <array>
#include <atomic>
#include "Engine.h"

class WavecrestProcessor : public juce::AudioProcessor {
public:
  WavecrestProcessor();
  ~WavecrestProcessor() override = default;

  void prepareToPlay(double sampleRate, int samplesPerBlock) override;
  void releaseResources() override {}
  bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
  void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

  juce::AudioProcessorEditor* createEditor() override;
  bool hasEditor() const override { return true; }

  const juce::String getName() const override { return "Wavecrest"; }
  bool acceptsMidi() const override { return true; }
  bool producesMidi() const override { return false; }
  bool isMidiEffect() const override { return false; }
  double getTailLengthSeconds() const override { return 4.0; }

  int getNumPrograms() override { return 1; }
  int getCurrentProgram() override { return 0; }
  void setCurrentProgram(int) override {}
  const juce::String getProgramName(int) override { return "Default"; }
  void changeProgramName(int, const juce::String&) override {}

  void getStateInformation(juce::MemoryBlock& destData) override;
  void setStateInformation(const void* data, int sizeInBytes) override;

  juce::AudioProcessorValueTreeState apvts;
  juce::MidiKeyboardState keyboardState;

  // Granular source: load a sample from disk (message thread). Returns false if the file can't be read.
  bool loadSampleFile(const juce::File& file);
  std::shared_ptr<const rev::GranSample> currentSample() const;

private:
  static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();
  void handleMidi(const juce::MidiMessage& m);

  void publishSample(std::shared_ptr<rev::GranSample> s);

  rev::Synth synth;
  // Samples are owned here (never freed on the audio thread). The audio thread only picks up a raw
  // pointer to the newest one through `incomingSample`; older ones stay alive in the history list.
  mutable juce::CriticalSection sampleLock;
  std::vector<std::shared_ptr<rev::GranSample>> sampleHistory;
  std::atomic<rev::GranSample*> incomingSample{nullptr};
  juce::String samplePath;
  std::array<std::atomic<float>*, rev::numParams> raw{};
  std::array<float, rev::numParams> values{};
  std::vector<float> scratch;

  JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(WavecrestProcessor)
};
