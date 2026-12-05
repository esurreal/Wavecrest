#include "PluginEditor.h"

using namespace rev;

namespace {
const juce::Colour kBg(0xff101319), kPanel(0xff1b2027), kAccent(0xff35d0c6), kText(0xffd8dbe0), kDim(0xff8a909a), kViewBg(0xff0c0f14);
}

// ------------------------------------------------------------------ wavetable view
WaveView::WaveView(juce::AudioProcessorValueTreeState& s, const char* tableId, const char* posId)
    : tableParam(s.getRawParameterValue(tableId)), posParam(s.getRawParameterValue(posId)) {
  startTimerHz(20);
}

void WaveView::timerCallback() {
  const int t = (int)tableParam->load();
  const float p = posParam->load();
  if (t != lastTable || std::fabs(p - lastPos) > 1e-4f) { lastTable = t; lastPos = p; repaint(); }
}

void WaveView::paint(juce::Graphics& g) {
  auto b = getLocalBounds().toFloat();
  g.setColour(kViewBg);
  g.fillRoundedRectangle(b, 6.f);
  g.setColour(juce::Colour(0xff252b34));
  g.drawLine(b.getX() + 4.f, b.getCentreY(), b.getRight() - 4.f, b.getCentreY(), 1.f);

  const int t = juce::jlimit(0, kNumTables - 1, (int)tableParam->load());
  const float pos = juce::jlimit(0.f, 1.f, posParam->load());
  const float x = pos * (float)(kFrames - 1);
  const int f0 = juce::jmin(kFrames - 2, (int)x);
  const float ft = x - (float)f0;
  const float* a0 = WaveTables::get().frame(t, 0, f0);
  const float* a1 = WaveTables::get().frame(t, 0, f0 + 1);

  juce::Path path;
  const int points = 220;
  const float w = b.getWidth() - 8.f, h = b.getHeight() * 0.5f - 6.f;
  for (int i = 0; i <= points; ++i) {
    const int idx = juce::jmin(kTableSize - 1, i * kTableSize / points);
    const float s = a0[idx] + (a1[idx] - a0[idx]) * ft;
    const float px = b.getX() + 4.f + w * (float)i / (float)points;
    const float py = b.getCentreY() - s * h;
    if (i == 0) path.startNewSubPath(px, py); else path.lineTo(px, py);
  }
  g.setColour(kAccent);
  g.strokePath(path, juce::PathStrokeType(1.6f));
  g.setColour(kDim);
  g.setFont(juce::Font(11.f));
  g.drawText(juce::String(tableName(t)), getLocalBounds().reduced(8, 3), juce::Justification::topLeft);
}

// ------------------------------------------------------------------ granular sample view
GrainView::GrainView(WavecrestProcessor& p) : proc(p) {
  posParam = proc.apvts.getRawParameterValue("gPos");
  sprayParam = proc.apvts.getRawParameterValue("gSpray");
  addAndMakeVisible(loadButton);
  loadButton.onClick = [this] { chooseFile(); };
  shown = proc.currentSample();
  startTimerHz(15);
}

void GrainView::chooseFile() {
  chooser = std::make_unique<juce::FileChooser>("Choose a sample for the granular source", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
  juce::Component::SafePointer<GrainView> safe(this);
  chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                       [safe](const juce::FileChooser& fc) {
                         if (safe == nullptr) return;
                         const juce::File f = fc.getResult();
                         if (f.existsAsFile() && !safe->proc.loadSampleFile(f))
                           juce::AlertWindow::showMessageBoxAsync(juce::MessageBoxIconType::WarningIcon, "Wavecrest", "That file could not be read as audio.");
                       });
}

void GrainView::resized() { loadButton.setBounds(getWidth() - 118, 4, 112, 20); }

void GrainView::timerCallback() {
  auto cur = proc.currentSample();
  const float pos = posParam->load(), spray = sprayParam->load();
  if (cur.get() != shown.get() || std::fabs(pos - lastPos) > 1e-4f || std::fabs(spray - lastSpray) > 1e-4f) {
    shown = cur; lastPos = pos; lastSpray = spray; repaint();
  }
}

void GrainView::paint(juce::Graphics& g) {
  auto b = getLocalBounds().toFloat();
  g.setColour(kViewBg);
  g.fillRoundedRectangle(b, 6.f);

  g.setColour(kDim);
  g.setFont(juce::Font(11.f));
  juce::String label = "No sample";
  if (shown != nullptr)
    label = juce::String(shown->name) + "  (" + juce::String((double)shown->data.size() / (double)shown->rate, 1) + " s)";
  g.drawText(label, getLocalBounds().withTrimmedRight(124).reduced(8, 4).removeFromTop(20), juce::Justification::centredLeft, true);

  auto wave = b.reduced(6.f); wave.removeFromTop(26.f);
  g.setColour(juce::Colour(0xff252b34));
  g.drawLine(wave.getX(), wave.getCentreY(), wave.getRight(), wave.getCentreY(), 1.f);
  if (shown == nullptr || shown->peaks.empty()) return;

  const float pos = juce::jlimit(0.f, 1.f, posParam->load()), spray = juce::jlimit(0.f, 1.f, sprayParam->load());
  // spray range (wraps around the ends of the sample)
  g.setColour(kAccent.withAlpha(0.14f));
  const float half = spray * 0.5f;
  const float x0 = pos - half, x1 = pos + half;
  auto band = [&](float a, float z) { a = juce::jlimit(0.f, 1.f, a); z = juce::jlimit(0.f, 1.f, z); if (z > a) g.fillRect(wave.getX() + wave.getWidth() * a, wave.getY(), wave.getWidth() * (z - a), wave.getHeight()); };
  band(x0, x1);
  if (x0 < 0.f) band(1.f + x0, 1.f);
  if (x1 > 1.f) band(0.f, x1 - 1.f);

  const int buckets = (int)shown->peaks.size() / 2;
  const float h = wave.getHeight() * 0.5f;
  g.setColour(kAccent.withAlpha(0.85f));
  for (int i = 0; i < buckets; ++i) {
    const float x = wave.getX() + wave.getWidth() * (float)i / (float)buckets;
    g.drawLine(x, wave.getCentreY() - shown->peaks[(size_t)i * 2 + 1] * h, x, wave.getCentreY() - shown->peaks[(size_t)i * 2] * h, 1.f);
  }
  g.setColour(kText);
  const float mx = wave.getX() + wave.getWidth() * pos;
  g.drawLine(mx, wave.getY(), mx, wave.getBottom(), 1.5f);
}

// ------------------------------------------------------------------ panels
void WavecrestEditor::Cell::resized() {
  auto r = getLocalBounds().reduced(2);
  label.setBounds(r.removeFromTop(16));
  if (slider) slider->setBounds(r);
  if (combo) combo->setBounds(r.withSizeKeepingCentre(r.getWidth(), 24).translated(0, -8));
}

void WavecrestEditor::Panel::paint(juce::Graphics& g) {
  auto b = getLocalBounds().toFloat().reduced(2.f);
  g.setColour(kPanel);
  g.fillRoundedRectangle(b, 8.f);
  g.setColour(kAccent);
  g.setFont(juce::Font(13.f, juce::Font::bold));
  g.drawText(title.toUpperCase(), getLocalBounds().withHeight(header).reduced(pad + 2, 0), juce::Justification::centredLeft);
}

void WavecrestEditor::Panel::resized() {
  auto area = getLocalBounds().withTrimmedTop(header).reduced(pad, 0);
  if (view) view->setBounds(area.removeFromTop(viewH).reduced(0, 4));
  for (int i = 0; i < cells.size(); ++i)
    cells[i]->setBounds(area.getX() + (i % cols) * cellW, area.getY() + (i / cols) * cellH, cellW, cellH);
}

void WavecrestEditor::Content::layoutFor(int width) {
  const int margin = 6;
  int x = margin, y = margin, rowH = 0;
  for (auto* p : panels) {
    const int w = p->naturalWidth(), h = p->naturalHeight();
    if (x + w > width - margin && x > margin) { x = margin; y += rowH + margin; rowH = 0; }
    p->setBounds(x, y, w, h);
    x += w + margin; rowH = std::max(rowH, h);
  }
  setSize(width, y + rowH + margin);
}

WavecrestEditor::WavecrestEditor(WavecrestProcessor& p)
    : AudioProcessorEditor(&p), proc(p),
      keyboard(p.keyboardState, juce::MidiKeyboardComponent::horizontalKeyboard) {
  laf.setColour(juce::Slider::rotarySliderFillColourId, kAccent);
  laf.setColour(juce::Slider::thumbColourId, kText);
  laf.setColour(juce::Slider::rotarySliderOutlineColourId, juce::Colour(0xff343b46));
  laf.setColour(juce::Slider::textBoxTextColourId, kText);
  laf.setColour(juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
  laf.setColour(juce::Label::textColourId, kDim);
  laf.setColour(juce::ComboBox::backgroundColourId, juce::Colour(0xff272d36));
  laf.setColour(juce::ComboBox::textColourId, kText);
  laf.setColour(juce::ComboBox::outlineColourId, juce::Colour(0xff343b46));
  laf.setColour(juce::ComboBox::arrowColourId, kAccent);
  laf.setColour(juce::PopupMenu::backgroundColourId, juce::Colour(0xff222831));
  laf.setColour(juce::PopupMenu::textColourId, kText);
  laf.setColour(juce::PopupMenu::highlightedBackgroundColourId, kAccent.darker(0.5f));
  setLookAndFeel(&laf);

  const ParamDef* t = paramTable();
  Panel* current = nullptr;
  juce::String currentGroup;
  for (int i = 0; i < numParams; ++i) {
    const ParamDef& d = t[i];
    if (current == nullptr || currentGroup != d.group) {
      current = content.panels.add(new Panel());
      current->title = d.group; currentGroup = d.group;
      content.addAndMakeVisible(current);
    }
    auto* cell = current->cells.add(new Cell());
    current->addAndMakeVisible(cell);
    cell->label.setText(d.name, juce::dontSendNotification);
    cell->label.setJustificationType(juce::Justification::centred);
    cell->label.setFont(juce::Font(12.f));
    cell->addAndMakeVisible(cell->label);

    if (d.kind == 1) {
      cell->combo = std::make_unique<juce::ComboBox>();
      cell->combo->addItemList(juce::StringArray::fromTokens(d.choices, "|", ""), 1);
      cell->addAndMakeVisible(*cell->combo);
      cell->comboAtt = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment>(proc.apvts, d.id, *cell->combo);
    } else {
      cell->slider = std::make_unique<juce::Slider>(juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
      cell->slider->setTextBoxStyle(juce::Slider::TextBoxBelow, false, 70, 16);
      cell->slider->setDoubleClickReturnValue(true, d.def);
      cell->slider->setNumDecimalPlacesToDisplay(d.kind == 2 ? 0 : (d.mx - d.mn > 100 ? 0 : 2));
      cell->addAndMakeVisible(*cell->slider);
      cell->sliderAtt = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment>(proc.apvts, d.id, *cell->slider);
    }
  }

  for (auto* p : content.panels) {
    const int n = p->cells.size();
    p->cols = juce::jmin(n, 5);
    if (p->title.startsWith("Mod Matrix")) { p->cols = 3; p->cellW = 124; p->cellH = 88; }
    else if (p->title == "Filter") p->cols = 5;
    else if (p->title.startsWith("Env")) p->cols = 4;
    else if (p->title == "Voice") p->cols = 6;
    if (p->title == "Oscillator A") { p->view = std::make_unique<WaveView>(proc.apvts, "aWave", "aPos"); p->viewH = 74; }
    if (p->title == "Oscillator B") { p->view = std::make_unique<WaveView>(proc.apvts, "bWave", "bPos"); p->viewH = 74; }
    if (p->title == "Granular") { p->view = std::make_unique<GrainView>(proc); p->viewH = 132; }
    if (p->view) p->addAndMakeVisible(*p->view);
    p->setSize(p->naturalWidth(), p->naturalHeight());
  }

  viewport.setViewedComponent(&content, false);
  viewport.setScrollBarsShown(true, false);
  addAndMakeVisible(viewport);
  keyboard.setKeyWidth(26.f);
  keyboard.setLowestVisibleKey(36);
  keyboard.setColour(juce::MidiKeyboardComponent::keyDownOverlayColourId, kAccent);
  keyboard.setColour(juce::MidiKeyboardComponent::mouseOverKeyOverlayColourId, kAccent.withAlpha(0.4f));
  addAndMakeVisible(keyboard);

  setResizable(true, true);
  setResizeLimits(560, 420, 2000, 1300);
  setSize(1180, 720);
}

WavecrestEditor::~WavecrestEditor() { setLookAndFeel(nullptr); }

bool WavecrestEditor::isInterestedInFileDrag(const juce::StringArray& files) {
  for (auto& f : files) {
    const auto ext = juce::File(f).getFileExtension().toLowerCase();
    if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac") return true;
  }
  return false;
}

void WavecrestEditor::filesDropped(const juce::StringArray& files, int, int) {
  for (auto& f : files) {
    const auto ext = juce::File(f).getFileExtension().toLowerCase();
    if (ext == ".wav" || ext == ".aif" || ext == ".aiff" || ext == ".flac") { proc.loadSampleFile(juce::File(f)); break; }
  }
}

void WavecrestEditor::paint(juce::Graphics& g) {
  g.fillAll(kBg);
  g.setColour(kAccent);
  g.setFont(juce::Font(22.f, juce::Font::bold));
  g.drawText("WAVECREST", 14, 6, 240, 30, juce::Justification::centredLeft);
  g.setColour(kDim);
  g.setFont(juce::Font(12.f));
  g.drawText("wavetable synthesizer", 170, 6, 400, 30, juce::Justification::centredLeft);
}

void WavecrestEditor::resized() {
  auto r = getLocalBounds();
  r.removeFromTop(40);
  keyboard.setBounds(r.removeFromBottom(70));
  viewport.setBounds(r);
  content.layoutFor(viewport.getMaximumVisibleWidth());
}
