#pragma once
// Wavecrest wavetables. Eight original tables x 32 frames, generated at startup from spectra.
// Every frame is stored as 10 band-limited "mip" levels (1023, 511, 255 ... 1 harmonics), so the
// oscillator can pick a level that cannot alias for the note being played.
#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdint>
#include <vector>

namespace rev {

constexpr int kTableSize = 2048;
constexpr int kHarm = 1023;
constexpr int kMips = 10;
constexpr int kFrames = 32;
constexpr int kNumTables = 8;

using Cd = std::complex<double>;

// In-place radix-2 FFT. inverse=true uses e^{+i..} and applies no 1/N scaling.
inline void fftInPlace(std::vector<Cd>& a, bool inverse) {
  const int n = (int)a.size();
  for (int i = 1, j = 0; i < n; ++i) {
    int bit = n >> 1;
    for (; j & bit; bit >>= 1) j ^= bit;
    j ^= bit;
    if (i < j) std::swap(a[(size_t)i], a[(size_t)j]);
  }
  const double pi = 3.14159265358979323846;
  std::vector<Cd> tw((size_t)n / 2);
  for (int k = 0; k < n / 2; ++k) {
    const double ang = 2.0 * pi * k / n * (inverse ? 1.0 : -1.0);
    tw[(size_t)k] = Cd(std::cos(ang), std::sin(ang));
  }
  for (int len = 2; len <= n; len <<= 1) {
    const int half = len >> 1, step = n / len;
    for (int i = 0; i < n; i += len)
      for (int j = 0; j < half; ++j) {
        const Cd u = a[(size_t)(i + j)], v = a[(size_t)(i + j + half)] * tw[(size_t)(j * step)];
        a[(size_t)(i + j)] = u + v;
        a[(size_t)(i + j + half)] = u - v;
      }
  }
}

inline const char* tableName(int i) {
  static const char* n[kNumTables] = {"Basic Shapes", "Spectral Saw", "Vowels", "FM Glass", "Organ", "PWM", "Partial Sweep", "Metal"};
  return n[std::max(0, std::min(kNumTables - 1, i))];
}

class WaveTables {
public:
  static const WaveTables& get() { static const WaveTables t; return t; }

  // Pointer to kTableSize+1 samples (the last one repeats the first, for interpolation).
  const float* frame(int table, int mip, int fr) const {
    return data.data() + ((((size_t)table * kMips + (size_t)mip) * kFrames + (size_t)fr) * (kTableSize + 1));
  }

private:
  using Spec = std::vector<Cd>;   // harmonics 1..kHarm, value = (amplitude/2) * e^{i phase} for a cosine series
  std::vector<float> data;

  static constexpr double kPiD = 3.14159265358979323846;

  WaveTables() { build(); }

  static Spec blank() { return Spec((size_t)kHarm + 1, Cd(0, 0)); }
  static void addSin(Spec& s, int h, double amp) { if (h >= 1 && h <= kHarm) s[(size_t)h] += Cd(0.0, -amp * 0.5); }
  static void addPolar(Spec& s, int h, double amp, double phase) { if (h >= 1 && h <= kHarm) s[(size_t)h] += std::polar(amp * 0.5, phase); }

  static Spec lerpSpec(const Spec& a, const Spec& b, double t) {
    Spec r = blank();
    for (size_t h = 1; h <= (size_t)kHarm; ++h) r[h] = a[h] + (b[h] - a[h]) * t;
    return r;
  }
  static Spec keyLerp(const std::vector<Spec>& keys, double x) {
    const double vp = x * (double)(keys.size() - 1);
    const int k0 = std::min((int)keys.size() - 2, (int)vp);
    return lerpSpec(keys[(size_t)k0], keys[(size_t)k0 + 1], vp - (double)k0);
  }

  static std::vector<Spec> makeBasicKeys() {
    std::vector<Spec> k;
    { Spec s = blank(); addSin(s, 1, 1.0); k.push_back(s); }                                   // sine
    { Spec s = blank();                                                                          // triangle
      for (int h = 1; h <= kHarm; h += 2) addSin(s, h, 8.0 / (kPiD * kPiD * h * h) * (((h - 1) / 2) % 2 == 0 ? 1.0 : -1.0));
      k.push_back(s); }
    { Spec s = blank(); for (int h = 1; h <= kHarm; ++h) addSin(s, h, (2.0 / kPiD) / h); k.push_back(s); }          // saw
    { Spec s = blank(); for (int h = 1; h <= kHarm; h += 2) addSin(s, h, 4.0 / (kPiD * h)); k.push_back(s); }       // square
    { Spec s = blank(); const double d = 0.125;                                                                    // narrow pulse
      for (int h = 1; h <= kHarm; ++h) addPolar(s, h, 2.0 / (kPiD * h) * std::sin(kPiD * h * d), -kPiD * h * d);
      k.push_back(s); }
    return k;
  }

  static std::vector<Spec> makeMetalKeys() {
    std::vector<Spec> keys;
    for (int k = 0; k < 5; ++k) {
      uint32_t st = 12345u + (uint32_t)k * 977u;
      auto rnd = [&]() { st = st * 1664525u + 1013904223u; return (double)(st >> 8) / 16777216.0; };
      Spec s = blank();
      for (int h = 1; h <= 300; ++h) {
        const double r = rnd();
        double amp = std::pow(r, 2.5) / std::pow((double)h, 0.5);
        const double ph = rnd() * 2.0 * kPiD;
        if (h == 1) amp = std::max(amp, 0.8);
        addPolar(s, h, amp, ph);
      }
      keys.push_back(s);
    }
    return keys;
  }

  static Spec makeFrame(int t, double x, const std::vector<Spec>& basic, const std::vector<Spec>& metal) {
    Spec s = blank();
    switch (t) {
      case 0: return keyLerp(basic, x);
      case 1: {   // saw that opens up: nearly a sine at frame 0, a full saw at the last frame
        const double H = 1.4 * std::pow(150.0 / 1.4, x);
        for (int h = 1; h <= kHarm; ++h) addSin(s, h, (2.0 / kPiD) / h / std::sqrt(1.0 + std::pow(h / H, 4.0)));
        return s;
      }
      case 2: {   // vowel formants morphing a - e - i - o - u over a 110 Hz source
        static const double V[5][3] = {{800, 1150, 2900}, {400, 1600, 2700}, {350, 1700, 2700}, {450, 800, 2830}, {325, 700, 2530}};
        const double vp = x * 4.0; const int v0 = std::min(3, (int)vp); const double fr = vp - v0;
        double F[3]; for (int i = 0; i < 3; ++i) F[i] = V[v0][i] + (V[v0 + 1][i] - V[v0][i]) * fr;
        static const double gains[3] = {1.0, 0.6, 0.35};
        for (int h = 1; h <= kHarm; ++h) {
          const double f = h * 110.0; double env = 0;
          for (int i = 0; i < 3; ++i) { const double bw = std::max(90.0, 0.12 * F[i]); const double d = (f - F[i]) / bw; env += gains[i] * std::exp(-0.5 * d * d); }
          addSin(s, h, (0.03 + env) / std::pow((double)h, 0.8));
        }
        return s;
      }
      case 3: {   // two-operator FM, index sweeping up
        std::vector<Cd> a((size_t)kTableSize);
        const double I = 0.15 + x * 6.5;
        for (int n = 0; n < kTableSize; ++n) { const double ph = 2.0 * kPiD * n / kTableSize; a[(size_t)n] = Cd(std::sin(ph + I * std::sin(3.0 * ph)), 0.0); }
        fftInPlace(a, false);
        for (int h = 1; h <= kHarm; ++h) s[(size_t)h] = a[(size_t)h] / (double)kTableSize;
        return s;
      }
      case 4: {   // drawbar organ
        static const double K[5][8] = {{1, 0, 0, 0, 0, 0, 0, 0}, {1, .5, 0, 0, 0, 0, 0, 0}, {1, .8, .6, .3, 0, 0, 0, 0}, {1, .7, .9, .6, .4, .3, .2, 0}, {.8, .5, 1, .8, .7, .6, .5, .4}};
        const double vp = x * 4.0; const int k0 = std::min(3, (int)vp); const double fr = vp - k0;
        for (int h = 1; h <= 8; ++h) addSin(s, h, K[k0][h - 1] + (K[k0 + 1][h - 1] - K[k0][h - 1]) * fr);
        return s;
      }
      case 5: {   // pulse width sweep, 50% down to 3%
        const double d = 0.5 - 0.47 * x;
        for (int h = 1; h <= kHarm; ++h) addPolar(s, h, 2.0 / (kPiD * h) * std::sin(kPiD * h * d), -kPiD * h * d);
        return s;
      }
      case 6: {   // fundamental plus one partial that climbs from the 2nd to the 33rd harmonic
        const int m = 2 + (int)std::lround(x * 31.0);
        addSin(s, 1, 1.0); addSin(s, m, 0.85);
        for (int h = 2; h <= 40; ++h) addSin(s, h, 0.04 / h);
        return s;
      }
      default: return keyLerp(metal, x);
    }
  }

  static void synth(const Spec& s, int maxH, double scale, float* out) {
    std::vector<Cd> X((size_t)kTableSize, Cd(0, 0));
    const double taperStart = 0.8 * maxH;
    for (int h = 1; h <= maxH && h <= kHarm; ++h) {
      double w = 1.0;
      if (maxH >= 5 && h > taperStart) w = 0.5 * (1.0 + std::cos(kPiD * (h - taperStart) / (0.2 * maxH + 1.0)));
      const Cd c = s[(size_t)h] * scale * w;
      X[(size_t)h] = c; X[(size_t)(kTableSize - h)] = std::conj(c);
    }
    fftInPlace(X, true);
    for (int n = 0; n < kTableSize; ++n) out[n] = (float)X[(size_t)n].real();
    out[kTableSize] = out[0];
  }

  void build() {
    data.assign((size_t)kNumTables * kMips * kFrames * (kTableSize + 1), 0.f);
    const std::vector<Spec> basic = makeBasicKeys(), metal = makeMetalKeys();
    std::vector<float> full((size_t)kTableSize + 1);
    for (int t = 0; t < kNumTables; ++t)
      for (int f = 0; f < kFrames; ++f) {
        const Spec s = makeFrame(t, (double)f / (double)(kFrames - 1), basic, metal);
        synth(s, kHarm, 1.0, full.data());
        double peak = 0; for (int n = 0; n < kTableSize; ++n) peak = std::max(peak, (double)std::fabs(full[(size_t)n]));
        double e = 0; for (int h = 1; h <= kHarm; ++h) e += 2.0 * std::norm(s[(size_t)h]);
        const double rms = std::sqrt(e);
        double scale = 1.0;
        if (rms > 1e-9 && peak > 1e-9) scale = std::min(0.35 / rms, 0.9 / peak);   // same scale for every mip level
        for (int m = 0; m < kMips; ++m) synth(s, kHarm >> m, scale, data.data() + ((((size_t)t * kMips + (size_t)m) * kFrames + (size_t)f) * (kTableSize + 1)));
      }
  }
};

} // namespace rev
