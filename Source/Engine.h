#pragma once
// Wavecrest DSP engine. Pure C++17, no JUCE dependency, so it can be tested offline.
#include "Params.h"
#include "Tables.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

namespace rev {

constexpr float kPi = 3.14159265358979323846f;
constexpr int kMaxVoices = 16;
constexpr int kBlock = 16;
constexpr int kMaxUni = 8;
constexpr int kCombSize = 8192;

inline float fastTanh(float x) {
  if (x > 3.f) return 1.f;
  if (x < -3.f) return -1.f;
  const float x2 = x * x;
  return x * (27.f + x2) / (27.f + 9.f * x2);
}

struct Rng {
  uint32_t s = 22222u;
  float next() { s = s * 1664525u + 1013904223u; return (float)(s >> 8) * (1.0f / 8388608.0f) * 2.0f - 1.0f; }  // -1..1
};

inline float polyBlep(float t, float dt) {
  if (t < dt) { t /= dt; return t + t - t * t - 1.f; }
  if (t > 1.f - dt) { t = (t - 1.f) / dt; return t * t + t + t + 1.f; }
  return 0.f;
}

// Sub oscillator: 0 sine, 1 triangle, 2 square, 3 saw (band-limited with polyBLEP).
struct SubOsc {
  float phase = 0.f;
  float tick(int shape, float freq, float sr) {
    const float dt = std::min(freq / sr, 0.45f);
    phase += dt; if (phase >= 1.f) phase -= 1.f;
    const float t = phase;
    switch (shape) {
      case 0: return std::sin(2.f * kPi * t);
      case 1: return 1.f - 4.f * std::fabs(t - 0.5f);
      case 2: { float v = t < 0.5f ? 1.f : -1.f; v += polyBlep(t, dt); float t2 = t + 0.5f; if (t2 >= 1.f) t2 -= 1.f; v -= polyBlep(t2, dt); return v; }
      default: return 2.f * t - 1.f - polyBlep(t, dt);
    }
  }
};

struct Env {
  enum Stage { Idle, Attack, Decay, Sustain, Release };
  Stage st = Idle;
  float level = 0.f, cA = 0.f, cD = 0.f, cR = 0.f, sus = 0.f;
  static float coef(float tc, float sr) { return 1.f - std::exp(-1.f / (std::max(tc, 0.0004f) * sr)); }
  void set(float a, float d, float s, float r, float sr) { cA = coef(a / 1.8f, sr); cD = coef(d / 4.6f, sr); cR = coef(r / 4.6f, sr); sus = s; }
  void gateOn() { st = Attack; }
  void gateOff() { if (st != Idle) st = Release; }
  float tick() {
    switch (st) {
      case Attack:  level += (1.2f - level) * cA; if (level >= 1.f) { level = 1.f; st = Decay; } break;
      case Decay:   level += (sus - level) * cD;  if (std::fabs(level - sus) < 1e-4f) st = Sustain; break;
      case Sustain: level = sus; break;
      case Release: level -= level * cR; if (level < 1e-4f) { level = 0.f; st = Idle; } break;
      default: break;
    }
    return level;
  }
};

// Zero-delay-feedback 4-pole ladder (24 dB low-pass).
struct Ladder {
  float z[4] = {0, 0, 0, 0};
  void reset() { z[0] = z[1] = z[2] = z[3] = 0.f; }
  float process(float in, float G, float k, float pre) {
    const float om = 1.f - G, G2 = G * G, G3 = G2 * G, G4 = G3 * G;
    const float S = G3 * om * z[0] + G2 * om * z[1] + G * om * z[2] + om * z[3];
    const float yEst = (G4 * in * pre + S) / (1.f + k * G4);
    float x = fastTanh(in * pre - k * yEst);
    for (int i = 0; i < 4; ++i) { const float v = (x - z[i]) * G; const float y = v + z[i]; z[i] = y + v; x = y; }
    return x;
  }
};

// State-variable filter (12 dB): modes 0 LP, 1 BP, 2 HP, 3 Notch.
struct Svf {
  float s1 = 0.f, s2 = 0.f;
  void reset() { s1 = s2 = 0.f; }
  float process(float x, float g, float k, int mode) {
    const float hp = (x - (k + g) * s1 - s2) / (1.f + g * (k + g));
    const float bp = g * hp + s1; s1 = g * hp + bp;
    const float lp = g * bp + s2; s2 = g * bp + lp;
    switch (mode) { case 0: return lp; case 1: return bp * k; case 2: return hp; default: return lp + hp; }
  }
};

// ----------------------------------------------------------------------------- effects
struct Distort {
  float hold[2] = {0, 0}, lp[2] = {0, 0}, dcX[2] = {0, 0}, dcY[2] = {0, 0}, cnt = 0.f;
  static float fold(float x) { const float t = 0.25f * x + 0.25f; return 4.f * std::fabs(t - std::floor(t + 0.5f)) - 1.f; }
  float one(int ch, float x, int type, float g, float drive, bool sampleNow, float levels) {
    float y;
    switch (type) {
      case 0: { const float u = x * g; y = fastTanh(u + 0.25f * u * std::fabs(u)); break; }
      case 1: { const float u = x * g; y = u / (1.f + std::fabs(u)); break; }
      case 2: y = std::max(-1.f, std::min(1.f, x * g)); break;
      case 3: y = fold(x * g); break;
      default: {
        if (sampleNow) hold[ch] = std::floor(x * levels + 0.5f) / levels;
        y = hold[ch]; (void)drive; break;
      }
    }
    // DC blocker (the asymmetric tube curve and the folder both add offset)
    const float out = y - dcX[ch] + 0.995f * dcY[ch]; dcX[ch] = y; dcY[ch] = out;
    return out;
  }
  void process(float& l, float& r, int type, float drive, float toneHz, float mix, float sr) {
    const float g = 1.f + drive * drive * 40.f;
    const float factor = 1.f + drive * 24.f;
    cnt += 1.f; const bool sampleNow = cnt >= factor; if (sampleNow) cnt -= factor;
    const float levels = std::exp2(std::max(2.f, 14.f - drive * 11.f));
    const float comp = type == 4 ? 0.8f : 0.85f / std::sqrt(g);
    float wl = one(0, l, type, g, drive, sampleNow, levels) * (type == 4 ? 0.8f : std::max(0.25f, comp * 2.f));
    float wr = one(1, r, type, g, drive, sampleNow, levels) * (type == 4 ? 0.8f : std::max(0.25f, comp * 2.f));
    const float a = 1.f - std::exp(-2.f * kPi * std::min(toneHz, sr * 0.45f) / sr);
    lp[0] += (wl - lp[0]) * a; lp[1] += (wr - lp[1]) * a;
    l = l * (1.f - mix) + lp[0] * mix; r = r * (1.f - mix) + lp[1] * mix;
  }
};

struct Chorus {
  std::vector<float> bl, br; int w = 0; float ph = 0.f, sr = 44100.f;
  void prepare(float s) { sr = s; const int n = (int)(s * 0.06f) + 8; bl.assign((size_t)n, 0.f); br.assign((size_t)n, 0.f); w = 0; }
  float read(const std::vector<float>& b, float d) const {
    const int n = (int)b.size();
    float pos = (float)w - d; while (pos < 0.f) pos += (float)n;
    const int i0 = (int)pos; const float f = pos - (float)i0;
    return b[(size_t)(i0 % n)] * (1.f - f) + b[(size_t)((i0 + 1) % n)] * f;
  }
  void process(float& l, float& r, float rate, float depth, float mix) {
    bl[(size_t)w] = l; br[(size_t)w] = r;
    ph += rate / sr; if (ph >= 1.f) ph -= 1.f;
    const float dl = sr * (0.011f + 0.004f * depth * std::sin(2.f * kPi * ph));
    const float dr = sr * (0.011f + 0.004f * depth * std::sin(2.f * kPi * (ph + 0.5f)));
    const float wl = read(bl, dl), wr = read(br, dr);
    l = l * (1.f - 0.4f * mix) + wl * mix * 0.8f;
    r = r * (1.f - 0.4f * mix) + wr * mix * 0.8f;
    if (++w >= (int)bl.size()) w = 0;
  }
};

struct Phaser {
  float z[2][6] = {{0}}, fbv[2] = {0, 0}, ph = 0.f, aL = 0.f, aR = 0.f;
  static float coeff(float f, float sr) { const float g = std::tan(kPi * std::min(f, sr * 0.45f) / sr); return (g - 1.f) / (g + 1.f); }
  void setBlock(float rate, float depth, int c, float sr) {
    ph += rate * (float)c / sr; ph -= std::floor(ph);
    const float sl = 0.5f + 0.5f * std::sin(2.f * kPi * ph), sr_ = 0.5f + 0.5f * std::sin(2.f * kPi * (ph + 0.25f));
    aL = coeff(250.f * std::exp2(depth * 4.5f * sl), sr);
    aR = coeff(250.f * std::exp2(depth * 4.5f * sr_), sr);
  }
  float one(int ch, float x, float a, float fb) {
    float y = x + fbv[ch] * fb;
    for (int s = 0; s < 6; ++s) { const float o = a * y + z[ch][s]; z[ch][s] = y - a * o; y = o; }
    fbv[ch] = fastTanh(y);
    return y;
  }
  void process(float& l, float& r, float fb, float mix) {
    const float yl = one(0, l, aL, fb), yr = one(1, r, aR, fb);
    l = l * (1.f - 0.5f * mix) + yl * 0.5f * mix;
    r = r * (1.f - 0.5f * mix) + yr * 0.5f * mix;
  }
};

struct Delay {
  std::vector<float> bl, br; int w = 0; float sr = 44100.f, dt = 0.3f, lpL = 0.f, lpR = 0.f;
  void prepare(float s) { sr = s; const int n = (int)(s * 2.f) + 8; bl.assign((size_t)n, 0.f); br.assign((size_t)n, 0.f); w = 0; dt = 0.3f; lpL = lpR = 0.f; }
  float read(const std::vector<float>& b, float d) const {
    const int n = (int)b.size();
    float pos = (float)w - d; while (pos < 0.f) pos += (float)n;
    const int i0 = (int)pos; const float f = pos - (float)i0;
    return b[(size_t)(i0 % n)] * (1.f - f) + b[(size_t)((i0 + 1) % n)] * f;
  }
  void process(float& l, float& r, float time, float fb, float mix) {
    dt += (time - dt) * 0.0006f;
    const float d = std::max(2.f, dt * sr);
    const float dl = read(bl, d), dr = read(br, d);
    lpL += (dl - lpL) * 0.5f; lpR += (dr - lpR) * 0.5f;
    bl[(size_t)w] = l + lpR * fb;
    br[(size_t)w] = r + lpL * fb;
    l += dl * mix; r += dr * mix;
    if (++w >= (int)bl.size()) w = 0;
  }
};

struct Reverb {
  struct Comb {
    std::vector<float> b; int i = 0; float store = 0.f;
    void init(int n) { b.assign((size_t)n, 0.f); i = 0; store = 0.f; }
    float process(float in, float damp, float fb) {
      const float o = b[(size_t)i]; store = o * (1.f - damp) + store * damp; b[(size_t)i] = in + store * fb;
      if (++i >= (int)b.size()) i = 0;
      return o;
    }
  };
  struct Allpass {
    std::vector<float> b; int i = 0;
    void init(int n) { b.assign((size_t)n, 0.f); i = 0; }
    float process(float in) { const float bo = b[(size_t)i]; const float o = -in + bo; b[(size_t)i] = in + bo * 0.5f; if (++i >= (int)b.size()) i = 0; return o; }
  };
  Comb cl[8], cr[8]; Allpass al[4], ar[4];
  void prepare(float sr) {
    static const int ct[8] = {1116, 1188, 1277, 1356, 1422, 1491, 1557, 1617};
    static const int at[4] = {556, 441, 341, 225};
    const float sc = sr / 44100.f;
    for (int i = 0; i < 8; ++i) { cl[i].init((int)(ct[i] * sc)); cr[i].init((int)((ct[i] + 23) * sc)); }
    for (int i = 0; i < 4; ++i) { al[i].init((int)(at[i] * sc)); ar[i].init((int)((at[i] + 23) * sc)); }
  }
  void process(float& l, float& r, float size, float damp, float mix) {
    const float in = (l + r) * 0.015f;
    const float fb = size * 0.28f + 0.7f, d = damp * 0.4f;
    float sl = 0.f, sr_ = 0.f;
    for (int i = 0; i < 8; ++i) { sl += cl[i].process(in, d, fb); sr_ += cr[i].process(in, d, fb); }
    for (int i = 0; i < 4; ++i) { sl = al[i].process(sl); sr_ = ar[i].process(sr_); }
    l = l * (1.f - 0.3f * mix) + sl * 3.f * mix;
    r = r * (1.f - 0.3f * mix) + sr_ * 3.f * mix;
  }
};

// RBJ biquad, stereo.
struct Biquad {
  float b0 = 1.f, b1 = 0.f, b2 = 0.f, a1 = 0.f, a2 = 0.f, z1[2] = {0, 0}, z2[2] = {0, 0};
  bool on = false;
  void set(float nb0, float nb1, float nb2, float na0, float na1, float na2) { b0 = nb0 / na0; b1 = nb1 / na0; b2 = nb2 / na0; a1 = na1 / na0; a2 = na2 / na0; }
  void peak(float f, float db, float q, float sr) {
    on = std::fabs(db) > 0.05f; if (!on) return;
    const float A = std::pow(10.f, db / 40.f), w = 2.f * kPi * std::min(f, sr * 0.45f) / sr, cw = std::cos(w), al = std::sin(w) / (2.f * q);
    set(1.f + al * A, -2.f * cw, 1.f - al * A, 1.f + al / A, -2.f * cw, 1.f - al / A);
  }
  void lowShelf(float f, float db, float sr) {
    on = std::fabs(db) > 0.05f; if (!on) return;
    const float A = std::pow(10.f, db / 40.f), w = 2.f * kPi * f / sr, cw = std::cos(w), al = std::sin(w) * 0.5f * 1.41421356f, sA = 2.f * std::sqrt(A) * al;
    set(A * ((A + 1.f) - (A - 1.f) * cw + sA), 2.f * A * ((A - 1.f) - (A + 1.f) * cw), A * ((A + 1.f) - (A - 1.f) * cw - sA),
        (A + 1.f) + (A - 1.f) * cw + sA, -2.f * ((A - 1.f) + (A + 1.f) * cw), (A + 1.f) + (A - 1.f) * cw - sA);
  }
  void highShelf(float f, float db, float sr) {
    on = std::fabs(db) > 0.05f; if (!on) return;
    const float A = std::pow(10.f, db / 40.f), w = 2.f * kPi * std::min(f, sr * 0.45f) / sr, cw = std::cos(w), al = std::sin(w) * 0.5f * 1.41421356f, sA = 2.f * std::sqrt(A) * al;
    set(A * ((A + 1.f) + (A - 1.f) * cw + sA), -2.f * A * ((A - 1.f) + (A + 1.f) * cw), A * ((A + 1.f) + (A - 1.f) * cw - sA),
        (A + 1.f) - (A - 1.f) * cw + sA, 2.f * ((A - 1.f) - (A + 1.f) * cw), (A + 1.f) - (A - 1.f) * cw - sA);
  }
  float process(int ch, float x) {
    const float y = b0 * x + z1[ch];
    z1[ch] = b1 * x - a1 * y + z2[ch];
    z2[ch] = b2 * x - a2 * y;
    return y;
  }
};

struct Held { int note = 0; float vel = 0.f; };
template <int N> struct HeldList {
  std::array<Held, N> a; int n = 0;
  void remove(int note) { for (int i = 0; i < n; ++i) if (a[(size_t)i].note == note) { for (int j = i; j < n - 1; ++j) a[(size_t)j] = a[(size_t)j + 1]; --n; return; } }
  void add(int note, float vel) { remove(note); if (n < N) a[(size_t)n++] = {note, vel}; else { for (int j = 0; j < N - 1; ++j) a[(size_t)j] = a[(size_t)j + 1]; a[N - 1] = {note, vel}; } }
  bool contains(int note) const { for (int i = 0; i < n; ++i) if (a[(size_t)i].note == note) return true; return false; }
  void clear() { n = 0; }
};

// ----------------------------------------------------------------------------- oscillator helpers
struct OscCfg {
  const float* t0 = nullptr; const float* t1 = nullptr; float ft = 0.f;
  int n = 1, warp = 0; float warpAmt = 0.f, level = 0.f;
  float dt[kMaxUni] = {0}, wl[kMaxUni] = {0}, wr[kMaxUni] = {0}, wm[kMaxUni] = {0};
};

inline float readTable(const float* a0, const float* a1, float ft, float p) {
  const float x = p * (float)kTableSize;
  int i = (int)x; if (i > kTableSize - 1) i = kTableSize - 1;
  const float fr = x - (float)i;
  const float s0 = a0[i] + (a0[i + 1] - a0[i]) * fr;
  const float s1 = a1[i] + (a1[i + 1] - a1[i]) * fr;
  return s0 + (s1 - s0) * ft;
}

inline float warpPhase(int mode, float amt, float p) {
  switch (mode) {
    case 1: { const float m = 0.5f - 0.45f * amt; return p < m ? 0.5f * p / m : 0.5f + 0.5f * (p - m) / (1.f - m); }     // bend
    case 2: { const float q = p * (1.f + amt * 7.f); return q - std::floor(q); }                                       // sync
    case 3: { const float tri = p < 0.5f ? 2.f * p : 2.f - 2.f * p; return p + (tri - p) * amt; }                       // mirror
    case 4: { const float steps = 64.f - amt * 58.f; const float qz = std::floor(p * steps) / steps; return p + (qz - p) * std::min(1.f, amt * 8.f); }  // quantize
    case 5: return p - amt * std::sin(2.f * kPi * p) * 0.3f;                                                            // pinch
    default: return p;
  }
}

// ----------------------------------------------------------------------------- granular
constexpr int kMaxGrains = 24;
constexpr int kWinSize = 1024;

// A sample for the granular source: mono, peak-normalised, plus a min/max overview for drawing.
struct GranSample {
  std::vector<float> data;
  float rate = 44100.f;
  std::string name;
  std::vector<float> peaks;
  void computePeaks(int buckets = 600) {
    peaks.assign((size_t)buckets * 2, 0.f);
    const size_t n = data.size();
    if (n == 0) return;
    for (int b = 0; b < buckets; ++b) {
      const size_t a = n * (size_t)b / (size_t)buckets, z = std::max(a + 1, n * (size_t)(b + 1) / (size_t)buckets);
      float lo = 0.f, hi = 0.f;
      for (size_t i = a; i < z && i < n; ++i) { lo = std::min(lo, data[i]); hi = std::max(hi, data[i]); }
      peaks[(size_t)b * 2] = lo; peaks[(size_t)b * 2 + 1] = hi;
    }
  }
  void normalise(float target = 0.9f) {
    float pk = 0.f; for (float x : data) pk = std::max(pk, std::fabs(x));
    if (pk > 1e-6f) { const float g = target / pk; for (float& x : data) x *= g; }
  }
};

// Default sample so the granular source makes sound before anything is loaded:
// six seconds of a slowly morphing vowel pad (built from the Vowels wavetable) with a little breath noise.
inline GranSample makeBuiltinSample() {
  const float rate = 44100.f; const int n = (int)(rate * 6.f);
  GranSample s; s.rate = rate; s.name = "Built-in vowel pad"; s.data.assign((size_t)n, 0.f);
  const WaveTables& T = WaveTables::get();
  const float f0 = 261.63f; const int mip = 4;   // 63 harmonics: safe at 262 Hz for 44.1 kHz
  float ph[3] = {0.f, 0.33f, 0.71f}; const float det[3] = {0.9977f, 1.f, 1.0023f};
  Rng rng; float lp = 0.f;
  for (int i = 0; i < n; ++i) {
    const float t = (float)i / (float)n;
    const float x = 0.5f + 0.5f * std::sin(2.f * kPi * (t * 1.5f - 0.25f));   // sweeps the vowel table back and forth
    const float fx = x * (float)(kFrames - 1);
    const int fi = std::min(kFrames - 2, (int)fx); const float ft = fx - (float)fi;
    const float* a0 = T.frame(2, mip, fi); const float* a1 = T.frame(2, mip, fi + 1);
    float v = 0.f;
    for (int k = 0; k < 3; ++k) { ph[k] += f0 * det[k] / rate; if (ph[k] >= 1.f) ph[k] -= 1.f; v += readTable(a0, a1, ft, ph[k]); }
    lp += (rng.next() - lp) * 0.08f;
    const float edge = std::min(1.f, std::min(t, 1.f - t) / 0.05f);
    s.data[(size_t)i] = (v * 0.33f + lp * 0.25f) * (0.6f + 0.4f * std::sin(2.f * kPi * t * 3.f)) * edge;
  }
  s.normalise(); s.computePeaks();
  return s;
}

struct Grain {
  bool on = false; double pos = 0.0;
  float inc = 1.f, invDur = 0.f, panL = 0.f, panR = 0.f;
  int age = 0, dur = 1;
};

struct GranCfg {
  float center = 0.f, sizeSamples = 0.f, rate = 1.f, keySemis = 0.f, pitchRnd = 0.f, reverse = 0.f, width = 0.f, spray = 0.f;
  int len = 0;
};

inline const float* grainWindow(int shape) {
  struct Wins {
    float t[4][kWinSize];
    Wins() {
      for (int i = 0; i < kWinSize; ++i) {
        const float x = ((float)i + 0.5f) / (float)kWinSize;
        t[0][i] = 0.5f - 0.5f * std::cos(2.f * kPi * x);
        t[1][i] = 1.f - std::fabs(2.f * x - 1.f);
        t[2][i] = std::min(1.f, std::min(x, 1.f - x) / 0.25f);
        const float d = (x - 0.5f) / 0.17f; t[3][i] = std::exp(-0.5f * d * d);
      }
    }
  };
  static const Wins w;
  return w.t[std::max(0, std::min(3, shape))];
}

struct Voice {
  bool active = false, gate = false;
  int note = 60; float vel = 0.f; uint64_t age = 0;
  float noteCur = 60.f, noteTgt = 60.f, pitchOff = 0.f, driftP = 0.f, driftC = 0.f, rnd = 0.f;
  float phA[kMaxUni] = {0}, phB[kMaxUni] = {0}, lastA = 0.f, lastB = 0.f;
  SubOsc sub; float nzLp = 0.f;
  Ladder lad[2]; Svf svf[2];
  std::vector<float> comb[2]; int combW = 0;
  Env amp, e2, e3;
  float lfoPh[4] = {0}, lfoCur[4] = {0}, lfoPrev[4] = {0};
  Grain grains[kMaxGrains];
  float gTimer = 0.f, scanPos = 0.f;
};

// ----------------------------------------------------------------------------- synth
class Synth {
public:
  void prepare(double sampleRate) {
    sr = (float)sampleRate;
    tables = &WaveTables::get();
    grainWindow(0);
    chorus = Chorus(); delay = Delay(); reverb = Reverb(); phaser = Phaser(); dist = Distort();
    chorus.prepare(sr); delay.prepare(sr); reverb.prepare(sr);
    for (auto& v : voices) { v = Voice(); for (int ch = 0; ch < 2; ++ch) v.comb[ch].assign((size_t)kCombSize, 0.f); }
    for (int i = 0; i < numParams; ++i) pv[i] = paramTable()[i].def;
    phys.clear(); stack.clear(); sustained.clear();
    songPos = 0.0; for (int k = 0; k < 4; ++k) gLfoPh[k] = 0.f;
    for (int i = 0; i < numParams; ++i) rng.s += (uint32_t)i * 7919u;
    bqLow = Biquad(); bqMid = Biquad(); bqHigh = Biquad();
  }

  void setParams(const float* values) {
    for (int i = 0; i < numParams; ++i) pv[i] = values[i];
    updateSustain();
    for (auto& v : voices) {
      v.amp.set(p(env1A), p(env1D), p(env1S), p(env1R), sr);
      v.e2.set(p(env2A), p(env2D), p(env2S), p(env2R), sr);
      v.e3.set(p(env3A), p(env3D), p(env3S), p(env3R), sr);
    }
  }
  void setBpm(double b) { bpm = (float)std::max(20.0, std::min(400.0, b)); }
  void setTransport(bool playing, double ppqAtBlockStart) { if (playing) songPos = ppqAtBlockStart; }
  void setModWheel(float v) { modWheel = v; }
  void setPitchBend(float v) { bend = v; }
  // Hand the synth a sample for the granular source (nullptr = none). The caller keeps it alive.
  void setSample(const GranSample* s) { gs = s; for (auto& v : voices) for (auto& g : v.grains) g.on = false; }
  int activeVoices() const { int n = 0; for (auto& v : voices) if (v.active) ++n; return n; }

  void noteOn(int note, float vel) { sustained.remove(note); phys.add(note, vel); voiceNoteOn(note, vel); }
  void noteOff(int note) {
    if (sustainDown) { if (phys.contains(note)) sustained.add(note, 0.f); return; }
    physOff(note);
  }
  void setSustain(bool down) { pedalDown = down; updateSustain(); }
  void allNotesOff() { phys.clear(); stack.clear(); sustained.clear(); for (auto& v : voices) if (v.active) releaseVoice(v); }

  void render(float* L, float* R, int n) {
    int pos = 0;
    while (pos < n) { const int c = std::min(kBlock, n - pos); renderBlock(L + pos, R + pos, c); pos += c; }
  }

private:
  float p(int id) const { return pv[id]; }
  static float clamp01(float x) { return std::max(0.f, std::min(1.f, x)); }

  // Sustain = MIDI pedal OR the Hold switch.
  void updateSustain() {
    const bool eff = pedalDown || pv[hold] > 0.5f;
    if (eff == sustainDown) return;
    sustainDown = eff;
    if (!eff) { HeldList<32> tmp = sustained; sustained.clear(); for (int i = 0; i < tmp.n; ++i) physOff(tmp.a[(size_t)i].note); }
  }

  // ---------- voices
  void releaseVoice(Voice& v) { v.gate = false; v.amp.gateOff(); v.e2.gateOff(); v.e3.gateOff(); }

  void startVoice(int idx, int note, float vel, bool legato) {
    Voice& v = voices[(size_t)idx];
    if (!(legato && v.active && v.gate)) {
      const bool wasActive = v.active;
      v.noteCur = (p(glide) > 0.001f && lastNote >= 0) ? (float)lastNote : (float)note;
      v.pitchOff = rng.next() * p(drift) * 0.08f;
      if (!wasActive) {
        for (int ch = 0; ch < 2; ++ch) { v.lad[ch].reset(); v.svf[ch].reset(); std::fill(v.comb[ch].begin(), v.comb[ch].end(), 0.f); }
        v.combW = 0; v.nzLp = 0.f; v.lastA = v.lastB = 0.f;
      }
      for (int j = 0; j < kMaxUni; ++j) {
        v.phA[j] = frac(p(aPhase) + p(aRand) * (rng.next() * 0.5f + 0.5f));
        v.phB[j] = frac(p(bPhase) + p(bRand) * (rng.next() * 0.5f + 0.5f));
      }
      v.sub.phase = 0.f; v.gTimer = 0.f; v.scanPos = 0.f;
      v.rnd = rng.next();
      for (int k = 0; k < 4; ++k) {
        const bool retrig = (int)p(lfo1Retrig + k * kLfoStride) == 0;
        v.lfoPh[k] = retrig ? 0.f : gLfoPh[k];
        v.lfoPrev[k] = rng.next(); v.lfoCur[k] = rng.next();
      }
      v.amp.gateOn(); v.e2.gateOn(); v.e3.gateOn();
    }
    v.note = note; v.noteTgt = (float)note; v.vel = vel;
    v.gate = true; v.active = true; v.age = ++ageCounter;
  }
  static float frac(float x) { return x - std::floor(x); }

  int allocVoice(int note) {
    for (int i = 0; i < kMaxVoices; ++i) if (voices[(size_t)i].active && voices[(size_t)i].gate && voices[(size_t)i].note == note) return i;
    for (int i = 0; i < kMaxVoices; ++i) if (!voices[(size_t)i].active) return i;
    int best = -1; uint64_t bestAge = ~0ull;
    for (int i = 0; i < kMaxVoices; ++i) if (!voices[(size_t)i].gate && voices[(size_t)i].age < bestAge) { bestAge = voices[(size_t)i].age; best = i; }
    if (best >= 0) return best;
    for (int i = 0; i < kMaxVoices; ++i) if (voices[(size_t)i].age < bestAge) { bestAge = voices[(size_t)i].age; best = i; }
    return best;
  }

  void voiceNoteOn(int note, float vel) {
    if ((int)p(voiceMode) == 0) {
      startVoice(allocVoice(note), note, vel, false);
    } else {
      stack.add(note, vel);
      const bool legato = voices[0].active && voices[0].gate;
      startVoice(0, note, vel, legato);
      for (int i = 1; i < kMaxVoices; ++i) if (voices[(size_t)i].active && voices[(size_t)i].gate) releaseVoice(voices[(size_t)i]);
    }
    lastNote = note;
  }

  void physOff(int note) {
    phys.remove(note);
    if ((int)p(voiceMode) == 0) {
      for (auto& v : voices) if (v.active && v.gate && v.note == note) releaseVoice(v);
    } else {
      stack.remove(note);
      if (stack.n > 0) {
        const Held h = stack.a[(size_t)stack.n - 1];
        voices[0].noteTgt = (float)h.note; voices[0].note = h.note; lastNote = h.note;
      } else {
        for (auto& v : voices) if (v.active && v.gate) releaseVoice(v);
      }
    }
  }

  // ---------- oscillator setup (once per block per voice)
  void configOsc(OscCfg& c, int base, float freq, float dPos, float dWarp, float dLevel, float dDet, float dPan) {
    const int tbl = std::max(0, std::min(kNumTables - 1, (int)p(base + 0)));
    const float pos = clamp01(p(base + 1) + dPos);
    c.warp = (int)p(base + 2);
    c.warpAmt = clamp01(p(base + 3) + dWarp);
    c.level = std::max(0.f, std::min(1.5f, p(base + 7) + dLevel));
    c.n = std::max(1, std::min(kMaxUni, (int)p(base + 9)));
    const float det = clamp01(p(base + 10) + dDet), cents = det * det * 100.f;
    const float blend = p(base + 11), width = p(base + 12);
    const float panBase = std::max(-1.f, std::min(1.f, p(base + 8) + dPan));
    const float nyq = 0.45f * sr;

    float wt[kMaxUni], u[kMaxUni], wsum2 = 0.f, fHi = freq;
    for (int j = 0; j < c.n; ++j) {
      u[j] = c.n > 1 ? ((float)j / (float)(c.n - 1) - 0.5f) * 2.f : 0.f;
      const float fj = std::min(nyq, freq * std::exp2(u[j] * cents / 1200.f));
      c.dt[j] = fj / sr; fHi = std::max(fHi, fj);
      wt[j] = (1.f - blend) * (1.f - 0.8f * std::fabs(u[j])) + blend;
      wsum2 += wt[j] * wt[j];
    }
    const float norm = 1.f / std::sqrt(std::max(1e-6f, wsum2));
    for (int j = 0; j < c.n; ++j) {
      const float pj = std::max(0.f, std::min(1.f, 0.5f + 0.5f * panBase + 0.5f * u[j] * width * (1.f - std::fabs(panBase))));
      const float ang = pj * kPi * 0.5f, w = wt[j] * norm;
      c.wl[j] = 1.41421356f * std::cos(ang) * w; c.wr[j] = 1.41421356f * std::sin(ang) * w; c.wm[j] = w;
    }
    // choose the band-limited mip level that cannot alias at the highest unison voice
    float allowed = std::max(1.f, nyq / std::max(1.f, fHi));
    float extra = 1.f;
    switch (c.warp) { case 2: extra = 1.f + c.warpAmt * 7.f; break; case 3: extra = 1.f + c.warpAmt; break; case 5: extra = 1.f + c.warpAmt * 1.5f; break; case 6: extra = 1.f + c.warpAmt * 2.f; break; case 7: extra = 1.f + c.warpAmt * 2.f; break; default: break; }
    allowed = std::max(1.f, allowed / extra);
    int m = 0; while (m < kMips - 1 && (float)(kHarm >> m) > allowed) ++m;
    const float x = pos * (float)(kFrames - 1);
    const int f0 = std::min(kFrames - 2, (int)x);
    c.ft = x - (float)f0;
    c.t0 = tables->frame(tbl, m, f0); c.t1 = tables->frame(tbl, m, f0 + 1);
  }

  // ---------- granular
  void spawnGrain(Voice& v, const GranCfg& c) {
    Grain* g = nullptr;
    for (auto& x : v.grains) if (!x.on) { g = &x; break; }
    if (!g) return;
    float center = c.center + c.spray * 0.5f * rng.next(); center -= std::floor(center);
    g->pos = (double)center * (double)c.len;
    const float semis = c.keySemis + c.pitchRnd * rng.next();
    const float ratio = c.rate * std::exp2(semis / 12.f);
    const bool rev = (rng.next() * 0.5f + 0.5f) < c.reverse;
    g->inc = rev ? -ratio : ratio;
    g->dur = std::max(32, (int)c.sizeSamples); g->age = 0; g->invDur = 1.f / (float)g->dur;
    const float pj = 0.5f + 0.5f * rng.next() * c.width, ang = pj * kPi * 0.5f;
    g->panL = 1.41421356f * std::cos(ang); g->panR = 1.41421356f * std::sin(ang);
    g->on = true;
  }

  // ---------- rendering
  static float lfoShape(int shape, float ph, float prev, float cur) {
    switch (shape) {
      case 0: return std::sin(2.f * kPi * ph);
      case 1: return 4.f * std::fabs(ph - 0.5f) - 1.f;
      case 2: return 2.f * ph - 1.f;
      case 3: return 1.f - 2.f * ph;
      case 4: return ph < 0.5f ? 1.f : -1.f;
      case 5: return cur;
      default: { const float s = ph * ph * (3.f - 2.f * ph); return prev + (cur - prev) * s; }
    }
  }
  float lfoBeats(int k) const {
    static const float b[14] = {16.f, 8.f, 4.f, 2.f, 1.f, 0.5f, 0.25f, 0.125f, 2.f / 3.f, 1.f / 3.f, 1.f / 6.f, 1.5f, 0.75f, 0.375f};
    return b[std::max(0, std::min(13, (int)p(lfo1Div + k * kLfoStride)))];
  }
  float lfoHz(int k) const {
    if (p(lfo1Sync + k * kLfoStride) > 0.5f) return bpm / 60.f / lfoBeats(k);
    return p(lfo1Rate + k * kLfoStride);
  }

  void renderBlock(float* L, float* R, int c) {
    for (int k = 0; k < 4; ++k) { gLfoPh[k] += lfoHz(k) * (float)c / sr; gLfoPh[k] -= std::floor(gLfoPh[k]); }

    float mixL[kBlock] = {0}, mixR[kBlock] = {0};
    for (auto& v : voices) if (v.active) renderVoice(v, c, mixL, mixR);

    // ---- effects
    static const float dlyBeats[8] = {2.f, 1.5f, 1.f, 0.75f, 0.5f, 1.f / 3.f, 0.375f, 0.25f};
    const float dTime = p(dlSync) > 0.5f ? std::min(1.9f, dlyBeats[std::max(0, std::min(7, (int)p(dlDiv)))] * 60.f / bpm) : p(dlTime);
    const bool doDist = p(dsMix) > 0.001f, doCh = p(chMix) > 0.001f, doPh = p(phMix) > 0.001f, doDl = p(dlMix) > 0.001f, doRv = p(rvMix) > 0.001f;
    if (doPh) phaser.setBlock(p(phRate), p(phDepth), c, sr);
    bqLow.lowShelf(180.f, p(eqLow), sr); bqMid.peak(p(eqMidFreq), p(eqMid), 0.9f, sr); bqHigh.highShelf(5000.f, p(eqHigh), sr);
    const float vol = p(volume) * 1.6f;
    for (int i = 0; i < c; ++i) {
      float l = mixL[i], r = mixR[i];
      if (doDist) dist.process(l, r, (int)p(dsType), p(dsDrive), p(dsTone), p(dsMix), sr);
      if (doCh) chorus.process(l, r, p(chRate), p(chDepth), p(chMix));
      if (doPh) phaser.process(l, r, p(phFb), p(phMix));
      if (doDl) delay.process(l, r, dTime, p(dlFb), p(dlMix));
      if (doRv) reverb.process(l, r, p(rvSize), p(rvDamp), p(rvMix));
      if (bqLow.on) { l = bqLow.process(0, l); r = bqLow.process(1, r); }
      if (bqMid.on) { l = bqMid.process(0, l); r = bqMid.process(1, r); }
      if (bqHigh.on) { l = bqHigh.process(0, l); r = bqHigh.process(1, r); }
      L[i] = fastTanh(l * vol); R[i] = fastTanh(r * vol);
    }
    songPos += (double)c * (double)bpm / (60.0 * (double)sr);
  }

  void renderVoice(Voice& v, int c, float* mixL, float* mixR) {
    const float gt = p(glide);
    v.noteCur += (v.noteTgt - v.noteCur) * (gt > 0.001f ? 1.f - std::exp(-(float)c / (gt * 0.25f * sr)) : 1.f);
    v.driftP = 0.998f * v.driftP + 0.01f * rng.next();
    v.driftC = 0.998f * v.driftC + 0.01f * rng.next();

    // ---- LFOs (per voice)
    float lv[4];
    for (int k = 0; k < 4; ++k) {
      const bool sync = p(lfo1Sync + k * kLfoStride) > 0.5f, free_ = (int)p(lfo1Retrig + k * kLfoStride) == 1;
      float np;
      if (free_ && sync) { const double ph = songPos / (double)lfoBeats(k); np = (float)(ph - std::floor(ph)); }
      else np = v.lfoPh[k] + lfoHz(k) * (float)c / sr;
      if (np >= 1.f || (free_ && sync && np < v.lfoPh[k])) { v.lfoPrev[k] = v.lfoCur[k]; v.lfoCur[k] = rng.next(); np -= std::floor(np); }
      v.lfoPh[k] = np;
      lv[k] = lfoShape((int)p(lfo1Shape + k * kLfoStride), np, v.lfoPrev[k], v.lfoCur[k]);
    }

    // ---- mod matrix
    float src[numModSrc] = {0};
    src[SrcEnv2] = v.e2.level; src[SrcEnv3] = v.e3.level;
    for (int k = 0; k < 4; ++k) src[SrcLfo1 + k] = lv[k];
    src[SrcVelocity] = v.vel; src[SrcKey] = std::max(-1.f, std::min(1.f, (v.noteCur - 60.f) / 60.f));
    src[SrcWheel] = modWheel; src[SrcRandom] = v.rnd;
    float d[numModDst] = {0};
    for (int s = 0; s < kNumMods; ++s) {
      const int si = (int)p(m1Src + s * kModStride), di = (int)p(m1Dst + s * kModStride);
      if (si > 0 && di > 0 && si < numModSrc && di < numModDst) d[di] += src[si] * p(m1Amt + s * kModStride);
    }

    // ---- pitch
    const float driftAmt = p(drift);
    const float semis = v.noteCur + bend * p(bendRange) + v.pitchOff + v.driftP * driftAmt * 1.2f + d[DstPitchAll] * 24.f;
    const auto hz = [](float s) { return 440.f * std::exp2((s - 69.f) / 12.f); };
    const float sA = semis + 12.f * p(aOct) + p(aSemi) + p(aFine) / 100.f + d[DstPitchA] * 24.f;
    const float sB = semis + 12.f * p(bOct) + p(bSemi) + p(bFine) / 100.f + d[DstPitchB] * 24.f;

    OscCfg ca, cb;
    configOsc(ca, aWave, hz(sA), d[DstPosA], d[DstWarpA], d[DstLevelA], d[DstDetune], d[DstPan]);
    configOsc(cb, bWave, hz(sB), d[DstPosB], d[DstWarpB], d[DstLevelB], d[DstDetune], d[DstPan]);
    const float fmA = ca.warpAmt * 1.5f, fmB = cb.warpAmt * 1.5f;
    const bool needA = ca.level > 0.0005f || cb.warp == 6, needB = cb.level > 0.0005f || ca.warp == 6;
    const bool stereo = (ca.n > 1 && p(aWidth) > 0.001f) || (cb.n > 1 && p(bWidth) > 0.001f) || std::fabs(p(aPan) + d[DstPan]) > 0.001f || std::fabs(p(bPan) + d[DstPan]) > 0.001f;

    // ---- sub, noise
    const float subHz = std::min(0.45f * sr, hz(semis + 12.f * p(subOct)));
    const int subShp = (int)p(subShape);
    const float lsub = std::max(0.f, p(subLevel) + d[DstSub]), lnz = std::max(0.f, p(nzLevel) + d[DstNoise]);
    const float nzA = 0.02f + 0.98f * p(nzColor) * p(nzColor);
    const bool inA = (int)p(fInA) == 1, inB = (int)p(fInB) == 1, inS = (int)p(fInS) == 1;

    // ---- filter setup
    const int ftype = (int)p(fType);
    const float oct = p(keyTrack) * (v.noteCur - 60.f) / 12.f + d[DstCutoff] * 6.f + v.driftC * driftAmt;
    const float fc = std::max(20.f, std::min(std::min(20000.f, sr * 0.45f), p(cutoff) * std::exp2(oct)));
    const float g = std::tan(kPi * fc / sr), G = g / (1.f + g);
    const float resAmt = clamp01(p(res) + d[DstRes] * 0.5f);
    const float kLad = resAmt * 4.05f, kSvf = 2.f - 1.96f * resAmt;
    const float drv = 1.f + clamp01(p(drive) + d[DstDrive]) * 4.f;
    const float preLad = drv * (1.f + 0.4f * kLad);
    const float fmix = p(fMix);
    const float combD = std::max(2.f, std::min((float)(kCombSize - 2), sr / fc)), combFb = resAmt * 0.92f;

    auto filt = [&](int ch, float x) -> float {
      switch (ftype) {
        case 0: return 2.f * v.lad[ch].process(x * 0.5f, G, kLad, preLad);
        case 5: {
          std::vector<float>& b = v.comb[ch];
          float rp = (float)v.combW - combD; if (rp < 0.f) rp += (float)kCombSize;
          const int i0 = (int)rp; const float fr = rp - (float)i0;
          const float dl = b[(size_t)i0] * (1.f - fr) + b[(size_t)((i0 + 1) % kCombSize)] * fr;
          const float y = fastTanh(x + combFb * dl);
          b[(size_t)v.combW] = y;
          return y * (1.f - 0.5f * combFb);
        }
        default: return 2.f * fastTanh(v.svf[ch].process(fastTanh(x * 0.5f * drv), g, kSvf, ftype - 1));
      }
    };

    // ---- granular setup
    const float gLev = std::max(0.f, p(gLevel) + d[DstLevelG]);
    const int gLen = gs ? (int)gs->data.size() : 0;
    const bool gOn = gLen > 64 && gLev > 0.0005f;
    const bool inG = (int)p(gIn) == 1;
    GranCfg gc; const float* gData = nullptr; const float* gWin = nullptr;
    float gInterval = 1.f, gNorm = 0.f, gJit = p(gJitter);
    if (gOn) {
      gData = gs->data.data(); gWin = grainWindow((int)p(gShape));
      v.scanPos += p(gScan) * (float)c / sr * gs->rate / (float)gLen; v.scanPos -= std::floor(v.scanPos);
      gc.center = frac(p(gPos) + d[DstPosG] + v.scanPos);
      gc.sizeSamples = p(gSize) * 0.001f * sr;
      gc.rate = gs->rate / sr;
      gc.keySemis = ((int)p(gKey) == 1 ? semis - p(gRoot) : 0.f) + p(gPitch);
      gc.pitchRnd = p(gPitchRnd) * p(gPitchRnd) * 12.f;
      gc.reverse = p(gReverse); gc.width = p(gWidth); gc.spray = p(gSpray); gc.len = gLen;
      const float dens = std::max(1.f, p(gDensity));
      gInterval = sr / dens;
      const float overlap = std::max(1.f, std::min((float)kMaxGrains, dens * p(gSize) * 0.001f));
      gNorm = gLev * 1.4f / std::sqrt(overlap);
    }
    const bool stereoAll = stereo || (gOn && p(gWidth) > 0.001f);

    const float velGain = 0.3f + 0.7f * v.vel;
    const float ampMod = std::max(0.f, 1.f + d[DstAmp]);

    for (int i = 0; i < c; ++i) {
      float aL = 0.f, aR = 0.f, bL = 0.f, bR = 0.f, aM = 0.f, bM = 0.f;
      if (needA) {
        for (int j = 0; j < ca.n; ++j) {
          float& ph = v.phA[j]; ph += ca.dt[j]; if (ph >= 1.f) ph -= 1.f;
          float pp = ph;
          if (ca.warp == 6) { pp += v.lastB * fmA; pp -= std::floor(pp); } else if (ca.warp != 0 && ca.warp != 7) { pp = warpPhase(ca.warp, ca.warpAmt, pp); if (pp < 0.f || pp >= 1.f) pp -= std::floor(pp); }
          float s = readTable(ca.t0, ca.t1, ca.ft, pp);
          if (ca.warp == 7) s = Distort::fold(s * (1.f + ca.warpAmt * 4.f));
          aL += s * ca.wl[j]; aR += s * ca.wr[j]; aM += s * ca.wm[j];
        }
      }
      if (needB) {
        for (int j = 0; j < cb.n; ++j) {
          float& ph = v.phB[j]; ph += cb.dt[j]; if (ph >= 1.f) ph -= 1.f;
          float pp = ph;
          if (cb.warp == 6) { pp += v.lastA * fmB; pp -= std::floor(pp); } else if (cb.warp != 0 && cb.warp != 7) { pp = warpPhase(cb.warp, cb.warpAmt, pp); if (pp < 0.f || pp >= 1.f) pp -= std::floor(pp); }
          float s = readTable(cb.t0, cb.t1, cb.ft, pp);
          if (cb.warp == 7) s = Distort::fold(s * (1.f + cb.warpAmt * 4.f));
          bL += s * cb.wl[j]; bR += s * cb.wr[j]; bM += s * cb.wm[j];
        }
      }
      v.lastA = aM; v.lastB = bM;
      aL *= ca.level; aR *= ca.level; bL *= cb.level; bR *= cb.level;

      float gL = 0.f, gR = 0.f;
      if (gOn) {
        v.gTimer -= 1.f;
        if (v.gTimer <= 0.f) { spawnGrain(v, gc); v.gTimer += std::max(1.f, gInterval * (1.f + gJit * 0.8f * rng.next())); }
        for (int k = 0; k < kMaxGrains; ++k) {
          Grain& gr = v.grains[k];
          if (!gr.on) continue;
          const float w = gWin[(int)((float)gr.age * gr.invDur * (float)(kWinSize - 1))];
          const int i0 = (int)gr.pos; const float fr = (float)(gr.pos - (double)i0);
          const int i1 = i0 + 1 >= gLen ? 0 : i0 + 1;
          const float sm = (gData[i0] + (gData[i1] - gData[i0]) * fr) * w;
          gL += sm * gr.panL; gR += sm * gr.panR;
          gr.pos += (double)gr.inc;
          if (gr.pos >= (double)gLen || gr.pos < 0.0) gr.pos -= (double)gLen * std::floor(gr.pos / (double)gLen);
          if (++gr.age >= gr.dur) gr.on = false;
        }
        gL *= gNorm; gR *= gNorm;
      }

      float sn = 0.f;
      if (lsub > 0.001f) sn += v.sub.tick(subShp, subHz, sr) * lsub;
      if (lnz > 0.001f) { v.nzLp += (rng.next() - v.nzLp) * nzA; sn += v.nzLp * lnz; }

      float fL = 0.f, fR = 0.f, byL = 0.f, byR = 0.f;
      (inA ? fL : byL) += aL; (inA ? fR : byR) += aR;
      (inB ? fL : byL) += bL; (inB ? fR : byR) += bR;
      (inS ? fL : byL) += sn; (inS ? fR : byR) += sn;
      (inG ? fL : byL) += gL; (inG ? fR : byR) += gR;

      float oL, oR;
      if (stereoAll) {
        const float yL = filt(0, fL), yR = filt(1, fR);
        oL = fL + (yL - fL) * fmix + byL; oR = fR + (yR - fR) * fmix + byR;
      } else {
        const float yL = filt(0, fL);
        oL = fL + (yL - fL) * fmix + byL; oR = oL - byL + byR;
      }
      if (ftype == 5) { if (++v.combW >= kCombSize) v.combW = 0; }

      v.e2.tick(); v.e3.tick();
      const float gn = v.amp.tick() * velGain * ampMod * 0.5f;
      mixL[i] += oL * gn; mixR[i] += oR * gn;
    }
    if (v.amp.st == Env::Idle && !v.gate) v.active = false;
  }

  // ---------- state
  float sr = 44100.f, bpm = 120.f, modWheel = 0.f, bend = 0.f;
  float pv[numParams] = {0};
  const WaveTables* tables = nullptr;
  const GranSample* gs = nullptr;
  Voice voices[kMaxVoices];
  Rng rng;
  uint64_t ageCounter = 0;
  int lastNote = -1;
  HeldList<32> phys, sustained;
  HeldList<16> stack;
  bool sustainDown = false, pedalDown = false;
  double songPos = 0.0;
  float gLfoPh[4] = {0};
  Chorus chorus; Delay delay; Reverb reverb; Phaser phaser; Distort dist;
  Biquad bqLow, bqMid, bqHigh;
};

} // namespace rev
