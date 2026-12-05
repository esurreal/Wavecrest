#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace rev;

juce::AudioProcessorValueTreeState::ParameterLayout WavecrestProcessor::createLayout() {
  juce::AudioProcessorValueTreeState::ParameterLayout layout;
  const ParamDef* t = paramTable();
  for (int i = 0; i < numParams; ++i) {
    const ParamDef& d = t[i];
    const juce::ParameterID pid{d.id, 1};
    // Names must be unique per plugin for hosts, so prefix with the group.
    const juce::String fullName = juce::String(d.group) + " " + d.name;
    if (d.kind == 1) {
      layout.add(std::make_unique<juce::AudioParameterChoice>(
          pid, fullName, juce::StringArray::fromTokens(d.choices, "|", ""), (int)d.def));
    } else if (d.kind == 2) {
      layout.add(std::make_unique<juce::AudioParameterInt>(pid, fullName, (int)d.mn, (int)d.mx, (int)d.def));
    } else {
      layout.add(std::make_unique<juce::AudioParameterFloat>(
          pid, fullName, juce::NormalisableRange<float>(d.mn, d.mx, 0.0f, d.skew), d.def));
    }
  }
  return layout;
}

WavecrestProcessor::WavecrestProcessor()
    : AudioProcessor(BusesProperties().withOutput("Output", juce::AudioChannelSet::stereo(), true)),
      apvts(*this, nullptr, "STATE", createLayout()) {
  WaveTables::get();   // build the wavetables now (a fraction of a second) rather than on the audio thread
  publishSample(std::make_shared<GranSample>(makeBuiltinSample()));
  for (int i = 0; i < numParams; ++i) raw[(size_t)i] = apvts.getRawParameterValue(paramTable()[i].id);
}

void WavecrestProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
  synth.prepare(sampleRate);
  scratch.assign((size_t)std::max(1, samplesPerBlock), 0.f);
}

bool WavecrestProcessor::isBusesLayoutSupported(const BusesLayout& l) const {
  return l.getMainOutputChannelSet() == juce::AudioChannelSet::stereo();
}

void WavecrestProcessor::handleMidi(const juce::MidiMessage& m) {
  if (m.isNoteOn()) synth.noteOn(m.getNoteNumber(), m.getFloatVelocity());
  else if (m.isNoteOff()) synth.noteOff(m.getNoteNumber());
  else if (m.isPitchWheel()) synth.setPitchBend((float)(m.getPitchWheelValue() - 8192) / 8192.f);
  else if (m.isAllNotesOff() || m.isAllSoundOff()) synth.allNotesOff();
  else if (m.isController()) {
    if (m.getControllerNumber() == 1) synth.setModWheel((float)m.getControllerValue() / 127.f);
    else if (m.getControllerNumber() == 64) synth.setSustain(m.getControllerValue() >= 64);
  }
}

void WavecrestProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
  juce::ScopedNoDenormals noDenormals;
  if (auto* ns = incomingSample.exchange(nullptr)) synth.setSample(ns);
  const int n = buffer.getNumSamples();
  buffer.clear();

  // On-screen / computer keyboard events join the host MIDI stream.
  keyboardState.processNextMidiBuffer(midi, 0, n, true);

  for (int i = 0; i < numParams; ++i) values[(size_t)i] = raw[(size_t)i]->load();
  synth.setParams(values.data());

  double bpm = 120.0;
  if (auto* ph = getPlayHead())
    if (auto pos = ph->getPosition())
      if (auto b = pos->getBpm()) bpm = *b;
  synth.setBpm(bpm);

  // Lock the arpeggiator, LFO and delay to the host's beat position while it plays.
  bool playing = false; double ppq = 0.0;
  if (auto* ph = getPlayHead())
    if (auto pos = ph->getPosition()) {
      if (auto q = pos->getPpqPosition()) { ppq = *q; playing = pos->getIsPlaying(); }
    }
  synth.setTransport(playing, ppq);

  float* L = buffer.getWritePointer(0);
  float* R = buffer.getNumChannels() > 1 ? buffer.getWritePointer(1) : nullptr;
  if (R == nullptr) {
    if ((int)scratch.size() < n) scratch.resize((size_t)n);
    R = scratch.data();
  }

  int pos = 0;
  for (const auto meta : midi) {
    const int t = juce::jlimit(0, n, meta.samplePosition);
    if (t > pos) { synth.render(L + pos, R + pos, t - pos); pos = t; }
    handleMidi(meta.getMessage());
  }
  if (pos < n) synth.render(L + pos, R + pos, n - pos);
}

void WavecrestProcessor::publishSample(std::shared_ptr<GranSample> s) {
  GranSample* raw = s.get();
  {
    const juce::ScopedLock sl(sampleLock);
    sampleHistory.push_back(std::move(s));
    while (sampleHistory.size() > 8) sampleHistory.erase(sampleHistory.begin());   // far older than anything the audio thread can still hold
  }
  incomingSample.store(raw);
}

std::shared_ptr<const GranSample> WavecrestProcessor::currentSample() const {
  const juce::ScopedLock sl(sampleLock);
  return sampleHistory.empty() ? nullptr : sampleHistory.back();
}

bool WavecrestProcessor::loadSampleFile(const juce::File& file) {
  juce::AudioFormatManager fm;
  fm.registerBasicFormats();
  std::unique_ptr<juce::AudioFormatReader> reader(fm.createReaderFor(file));
  if (reader == nullptr || reader->numChannels == 0) return false;

  const juce::int64 maxLen = (juce::int64)(reader->sampleRate * 30.0);   // up to 30 seconds
  const int n = (int)juce::jmin(reader->lengthInSamples, maxLen);
  if (n < 256) return false;

  const int numCh = (int)juce::jmin<unsigned int>(reader->numChannels, 2u);
  juce::AudioBuffer<float> buf(numCh, n);
  if (!reader->read(&buf, 0, n, 0, true, true)) return false;

  auto s = std::make_shared<GranSample>();
  s->rate = (float)reader->sampleRate;
  s->name = file.getFileName().toStdString();
  s->data.resize((size_t)n);
  for (int i = 0; i < n; ++i) {
    float m = 0.f;
    for (int ch = 0; ch < numCh; ++ch) m += buf.getSample(ch, i);
    s->data[(size_t)i] = m / (float)numCh;
  }
  s->normalise();
  s->computePeaks();

  publishSample(std::move(s));
  samplePath = file.getFullPathName();
  apvts.state.setProperty("samplePath", samplePath, nullptr);
  return true;
}

juce::AudioProcessorEditor* WavecrestProcessor::createEditor() { return new WavecrestEditor(*this); }

void WavecrestProcessor::getStateInformation(juce::MemoryBlock& dest) {
  if (auto xml = apvts.copyState().createXml()) copyXmlToBinary(*xml, dest);
}

void WavecrestProcessor::setStateInformation(const void* data, int size) {
  if (auto xml = getXmlFromBinary(data, size))
    if (xml->hasTagName(apvts.state.getType())) {
      apvts.replaceState(juce::ValueTree::fromXml(*xml));
      // the granular sample is stored as a file path; reload it if it is still there
      const juce::String path = apvts.state.getProperty("samplePath").toString();
      if (path.isNotEmpty() && path != samplePath) {
        const juce::File f(path);
        if (f.existsAsFile()) loadSampleFile(f);
      }
    }
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new WavecrestProcessor(); }
