// Offline tests for the Wavecrest engine: table integrity, aliasing, stability of every combination,
// modulation, hold, CPU, and a demo render.
#include "../Source/Engine.h"
#include <chrono>
#include <cstdio>
#include <cstdint>
#include <vector>

using namespace rev;

static void writeWav(const char* path, const std::vector<float>& l, const std::vector<float>& r, int sr) {
  FILE* f = fopen(path, "wb"); uint32_t n = (uint32_t)l.size();
  uint32_t dataBytes = n * 4, riff = 36 + dataBytes, fmtLen = 16, rate = (uint32_t)sr, byteRate = (uint32_t)sr * 4;
  uint16_t fmt = 1, ch = 2, align = 4, bits = 16;
  fwrite("RIFF", 1, 4, f); fwrite(&riff, 4, 1, f); fwrite("WAVEfmt ", 1, 8, f); fwrite(&fmtLen, 4, 1, f);
  fwrite(&fmt, 2, 1, f); fwrite(&ch, 2, 1, f); fwrite(&rate, 4, 1, f); fwrite(&byteRate, 4, 1, f);
  fwrite(&align, 2, 1, f); fwrite(&bits, 2, 1, f); fwrite("data", 1, 4, f); fwrite(&dataBytes, 4, 1, f);
  for (uint32_t i = 0; i < n; ++i) {
    int16_t a = (int16_t)(std::max(-1.f, std::min(1.f, l[i])) * 32767), b = (int16_t)(std::max(-1.f, std::min(1.f, r[i])) * 32767);
    fwrite(&a, 2, 1, f); fwrite(&b, 2, 1, f);
  }
  fclose(f);
}

static void defaults(float* v) { for (int i = 0; i < numParams; ++i) v[i] = paramTable()[i].def; }

static void run(Synth& s, std::vector<float>& L, std::vector<float>& R, int sr, double secs, double bpm,
                const std::vector<int>& notes, double offAtSec, bool hostPlaying = true) {
  const int total = (int)(sr * secs); L.assign((size_t)total, 0.f); R.assign((size_t)total, 0.f);
  s.setBpm(bpm);
  int pos = 0; const int blk = 237; bool pressed = false, released = false;
  while (pos < total) {
    const int n = std::min(blk, total - pos);
    s.setTransport(hostPlaying, (double)pos / sr * bpm / 60.0);
    if (!pressed) { for (int nt : notes) s.noteOn(nt, 0.8f); pressed = true; }
    if (!released && offAtSec >= 0 && pos >= (int)(offAtSec * sr)) { for (int nt : notes) s.noteOff(nt); released = true; }
    s.render(L.data() + pos, R.data() + pos, n); pos += n;
  }
}

static bool sane(const char* name, const std::vector<float>& l, const std::vector<float>& r, bool needSound = true, bool print = true) {
  double peak = 0, sum = 0; bool bad = false;
  for (size_t i = 0; i < l.size(); ++i) {
    if (!std::isfinite(l[i]) || !std::isfinite(r[i])) bad = true;
    peak = std::max(peak, (double)std::max(std::fabs(l[i]), std::fabs(r[i]))); sum += l[i] * l[i] + r[i] * r[i];
  }
  const double rms = std::sqrt(sum / (2.0 * (double)l.size()));
  const bool ok = !bad && peak <= 1.001 && (!needSound || rms > 0.003);
  if (print || !ok) printf("%-34s peak=%.3f rms=%.4f %s\n", name, peak, rms, ok ? "ok" : "FAIL");
  return ok;
}

static double centroidHz(const std::vector<float>& l, size_t off, int sr) {
  const int N = 8192; std::vector<Cd> X((size_t)N);
  for (int n = 0; n < N; ++n) { const double w = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * n / N); X[(size_t)n] = Cd(l[off + (size_t)n] * w, 0); }
  fftInPlace(X, false);
  double num = 0, den = 0; for (int k = 1; k < N / 2; ++k) { const double e = std::norm(X[(size_t)k]); num += e * k * (double)sr / N; den += e; }
  return num / std::max(1e-20, den);
}
static double hfRms(const std::vector<float>& l, size_t a, size_t b) { double s = 0; for (size_t i = a + 1; i < b && i < l.size(); ++i) { const double d = l[i] - l[i - 1]; s += d * d; } return std::sqrt(s / (double)std::max<size_t>(1, b - a)); }
static double rmsOf(const std::vector<float>& l, size_t a, size_t b) { double s = 0; for (size_t i = a; i < b && i < l.size(); ++i) s += l[i] * l[i]; return std::sqrt(s / (double)std::max<size_t>(1, b - a)); }

int main() {
  const int sr = 48000; bool ok = true; float v[numParams]; std::vector<float> L, R;
  const WaveTables& T = WaveTables::get();

  { // 1. Tables: finite, bounded, and each mip level really is band-limited.
    bool good = true; double worstPeak = 0, worstLeak = 0;
    for (int t = 0; t < kNumTables; ++t) for (int f = 0; f < kFrames; ++f) for (int m = 0; m < kMips; ++m) {
      const float* fr = T.frame(t, m, f);
      double pk = 0; for (int n = 0; n <= kTableSize; ++n) { if (!std::isfinite(fr[n])) good = false; pk = std::max(pk, (double)std::fabs(fr[n])); }
      worstPeak = std::max(worstPeak, pk);
      if (std::fabs(fr[0] - fr[kTableSize]) > 1e-6) { good = false; printf("  guard sample mismatch t%d f%d m%d\n", t, f, m); }
      if (pk < 0.004) { good = false; printf("  silent frame t%d f%d m%d (peak %.4f)\n", t, f, m, pk); }
      if (m >= 3 && (f % 8 == 0)) {   // leakage above the level's harmonic limit
        std::vector<Cd> X((size_t)kTableSize); for (int n = 0; n < kTableSize; ++n) X[(size_t)n] = Cd(fr[n], 0);
        fftInPlace(X, false);
        const int lim = kHarm >> m; double above = 0, tot = 0;
        for (int h = 1; h < kTableSize / 2; ++h) { const double e = std::norm(X[(size_t)h]); tot += e; if (h > lim + 1) above += e; }
        worstLeak = std::max(worstLeak, above / std::max(1e-12, tot));
      }
    }
    good = good && worstPeak < 1.3 && worstLeak < 1e-8;
    printf("%-34s worstPeak=%.3f worstLeak=%.1e %s\n", "wavetables (8x32x10)", worstPeak, worstLeak, good ? "ok" : "FAIL"); ok &= good;
  }

  { // 2. Aliasing: a high saw note must have almost no energy between the harmonics.
    struct Case { int note; int warp; float amt; const char* name; };
    const Case cases[] = {{96, 0, 0.f, "C7 plain saw"}, {84, 0, 0.f, "C6 plain saw"}, {84, 2, 0.5f, "C6 sync warp"}, {84, 6, 0.4f, "C6 FM warp"}};
    for (const Case& c : cases) {
      Synth s; s.prepare(sr); defaults(v);
      v[aWave] = 1; v[aPos] = 1; v[aUni] = 1; v[aRand] = 0; v[aWarp] = (float)c.warp; v[aWarpAmt] = c.amt; v[bLevel] = 0.f;
      if (c.warp == 6) { v[bLevel] = 0.f; v[bWave] = 0; v[bPos] = 0; v[bOct] = 0; v[bFine] = 0; }
      v[fMix] = 0; v[dlMix] = 0; v[rvMix] = 0; v[chMix] = 0; v[env1A] = 0.001f; v[env1S] = 1; v[drift] = 0; v[m1Amt] = 0;
      s.setParams(v); run(s, L, R, sr, 1.0, 120.0, {c.note}, -1);
      const int N = 16384; std::vector<Cd> X((size_t)N);
      const size_t off = 20000;
      for (int n = 0; n < N; ++n) { const double w = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * n / N); X[(size_t)n] = Cd(L[off + (size_t)n] * w, 0); }
      fftInPlace(X, false);
      const double f0 = 440.0 * std::pow(2.0, (c.note - 69) / 12.0), bin = (double)sr / N;
      double harm = 0, inharm = 0;
      for (int k = 3; k < N / 2; ++k) {
        const double f = k * bin, h = f / f0; const double dist = std::fabs(h - std::round(h)) * f0 / bin;
        const double e = std::norm(X[(size_t)k]);
        if (dist < 4.0) harm += e; else inharm += e;
      }
      const double db = 10.0 * std::log10(std::max(1e-20, inharm) / std::max(1e-20, harm));
      const bool good = db < (c.warp == 0 ? -45.0 : -25.0);
      printf("%-34s inharmonic energy %.1f dB %s\n", c.name, db, good ? "ok" : "FAIL"); ok &= good;
    }
  }

  { // 3. Every table x warp x filter type, with big unison: finite, in range, audible.
    bool all = true; int count = 0;
    for (int tb = 0; tb < kNumTables; ++tb) for (int wp = 0; wp < 8; ++wp) for (int ft = 0; ft < 6; ++ft) {
      Synth s; s.prepare(sr); defaults(v);
      v[aWave] = (float)tb; v[aPos] = 0.37f; v[aWarp] = (float)wp; v[aWarpAmt] = 0.7f; v[aUni] = 5;
      v[bWave] = (float)((tb + 3) % 8); v[bLevel] = 0.6f; v[bWarp] = (float)((wp + 2) % 8); v[bWarpAmt] = 0.5f; v[bUni] = 3;
      v[fType] = (float)ft; v[res] = 0.85f; v[cutoff] = 2200; v[subLevel] = 0.3f; v[nzLevel] = 0.1f;
      s.setParams(v); run(s, L, R, sr, 0.5, 120.0, {40, 52, 67}, 0.35);
      if (!sane("", L, R, true, false)) { printf("  failed at table %d warp %d filter %d\n", tb, wp, ft); all = false; }
      ++count;
    }
    printf("%-34s %d combinations %s\n", "tables x warps x filters", count, all ? "ok" : "FAIL"); ok &= all;
  }

  { // 4. Every effect at aggressive settings.
    bool all = true;
    for (int dt = 0; dt < 5; ++dt) {
      Synth s; s.prepare(sr); defaults(v);
      v[dsType] = (float)dt; v[dsDrive] = 0.9f; v[dsMix] = 1; v[chMix] = 0.8f; v[phMix] = 1; v[phFb] = 0.85f; v[dlMix] = 0.5f; v[dlFb] = 0.9f; v[rvMix] = 0.7f; v[rvSize] = 1;
      v[eqLow] = 12; v[eqMid] = -12; v[eqHigh] = 12;
      s.setParams(v); run(s, L, R, sr, 2.0, 124.0, {48, 55, 60}, 1.0);
      char nm[40]; snprintf(nm, sizeof nm, "fx rack, distortion type %d", dt);
      all &= sane(nm, L, R);
    }
    ok &= all;
  }

  { // 5. Mod matrix does something: LFO 1 -> A Level (tremolo) must make the loudness move; off it must not.
    auto depth = [&](float amt) {
      Synth s; s.prepare(sr); defaults(v); v[m2Src] = 3; v[m2Dst] = 4; v[m2Amt] = amt; v[lfo1Rate] = 4.f; v[lfo1Shape] = 0;
      v[m1Amt] = 0; v[aUni] = 1; v[bLevel] = 0; v[env1S] = 1; v[chMix] = 0; v[dlMix] = 0; v[rvMix] = 0; v[drift] = 0;
      s.setParams(v); run(s, L, R, sr, 2.0, 120.0, {55}, -1);
      double lo = 1e9, hi = 0; const size_t w = sr / 20;
      for (size_t a = sr / 2; a + w < L.size(); a += w) { const double r = rmsOf(L, a, a + w); lo = std::min(lo, r); hi = std::max(hi, r); }
      return hi / std::max(1e-9, lo);
    };
    const double on = depth(0.9f), off = depth(0.f);
    const bool good = on > 3.0 && off < 1.3;
    printf("%-34s loudness swing on=%.1fx off=%.2fx %s\n", "mod matrix: LFO -> A Level", on, off, good ? "ok" : "FAIL"); ok &= good;
  }

  { // 6. Position morph changes the sound, and Env 2 -> Cutoff opens the filter at the start of a note.
    auto cen = [&](float pos) {
      Synth s; s.prepare(sr); defaults(v); v[aUni] = 1; v[bLevel] = 0; v[aWave] = 1; v[aPos] = pos; v[fMix] = 0; v[chMix] = 0; v[dlMix] = 0; v[rvMix] = 0; v[drift] = 0; s.setParams(v);
      run(s, L, R, sr, 1.0, 120.0, {48}, -1); return centroidHz(L, sr / 4, sr);
    };
    const double c0 = cen(0.0f), c1 = cen(1.0f);
    const bool good = c1 > c0 * 2.5;
    printf("%-34s spectral centroid pos0=%.0f Hz pos1=%.0f Hz %s\n", "wavetable position morph", c0, c1, good ? "ok" : "FAIL"); ok &= good;

    Synth s3; s3.prepare(sr); defaults(v); v[aUni] = 1; v[bLevel] = 0; v[aWave] = 1; v[aPos] = 1.0f; v[cutoff] = 400; v[m1Amt] = 0.9f; v[env2D] = 0.25f; v[env2S] = 0; v[chMix] = 0; v[dlMix] = 0; v[rvMix] = 0; v[drift] = 0;
    s3.setParams(v); run(s3, L, R, sr, 1.5, 120.0, {60}, -1);
    const double early = hfRms(L, (size_t)(0.01 * sr), (size_t)(0.12 * sr)), late = hfRms(L, (size_t)(1.0 * sr), (size_t)(1.4 * sr));
    const bool good2 = early > late * 2.0;
    printf("%-34s high-freq energy early=%.4f late=%.4f %s\n", "Env 2 -> Cutoff opens on attack", early, late, good2 ? "ok" : "FAIL"); ok &= good2;
  }

  { // 7. Unison widens the stereo image; Hold keeps notes ringing after release.
    Synth s; s.prepare(sr); defaults(v); v[aUni] = 7; v[aWidth] = 1; v[aDet] = 0.5f; v[bLevel] = 0; v[chMix] = 0; v[dlMix] = 0; v[rvMix] = 0; s.setParams(v);
    run(s, L, R, sr, 1.5, 120.0, {48, 55}, -1, false);
    double diff = 0, tot = 0; for (size_t i = sr / 2; i < L.size(); ++i) { diff += std::fabs(L[i] - R[i]); tot += std::fabs(L[i]) + std::fabs(R[i]); }
    const double width = diff / std::max(1e-9, tot);
    printf("%-34s side/total=%.3f %s\n", "unison stereo width", width, width > 0.05 ? "ok" : "FAIL"); ok &= width > 0.05;

    Synth h; h.prepare(sr); defaults(v); v[hold] = 1; v[env1R] = 0.05f; v[dlMix] = 0; v[rvMix] = 0; h.setParams(v);
    run(h, L, R, sr, 2.0, 120.0, {60}, 0.5);
    const double held = rmsOf(L, (size_t)(1.2 * sr), (size_t)(1.9 * sr));
    v[hold] = 0; h.setParams(v);
    std::vector<float> L2((size_t)sr), R2((size_t)sr); h.render(L2.data(), R2.data(), sr / 2); h.render(L2.data(), R2.data(), sr / 2);
    const double after = rmsOf(L2, sr / 2, (size_t)sr);
    const bool good = held > 0.01 && after < 0.002;
    printf("%-34s held=%.4f afterRelease=%.5f %s\n", "hold switch", held, after, good ? "ok" : "FAIL"); ok &= good;
  }

  { // 8. Mono mode with glide stays on one voice; voice stealing with 24 notes.
    Synth s; s.prepare(sr); defaults(v); v[voiceMode] = 1; v[glide] = 0.2f; s.setParams(v);
    s.noteOn(48, 0.8f); std::vector<float> a(4800), b(4800); s.render(a.data(), b.data(), 4800); s.noteOn(55, 0.8f); s.render(a.data(), b.data(), 4800); s.noteOn(60, 0.8f); s.render(a.data(), b.data(), 4800);
    const bool one = s.activeVoices() == 1; printf("%-34s activeVoices=%d %s\n", "mono mode", s.activeVoices(), one ? "ok" : "FAIL"); ok &= one;
    Synth t; t.prepare(sr); defaults(v); t.setParams(v);
    std::vector<int> many; for (int i = 0; i < 24; ++i) many.push_back(36 + i * 2);
    run(t, L, R, sr, 2.0, 120.0, many, 1.0, false); ok &= sane("24 notes (voice stealing)", L, R);
  }

  { // 9. Worst-case CPU: 16 voices, both oscillators at 8x unison, ladder filter, full effects.
    Synth s; s.prepare(sr); defaults(v);
    v[aUni] = 8; v[bUni] = 8; v[bLevel] = 0.8f; v[aWidth] = 1; v[bWidth] = 1; v[subLevel] = 0.3f; v[env1S] = 1;
    v[aWarp] = 2; v[aWarpAmt] = 0.3f; v[chMix] = 0.4f; v[phMix] = 0.5f; v[dlMix] = 0.3f; v[rvMix] = 0.3f; v[dsMix] = 0.3f; v[eqLow] = 3;
    s.setParams(v);
    std::vector<int> sixteen; for (int i = 0; i < 16; ++i) sixteen.push_back(36 + i * 3);
    const auto t0 = std::chrono::steady_clock::now();
    run(s, L, R, sr, 4.0, 120.0, sixteen, -1, false);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("%-34s 4.0 s of audio in %.2f s (%.0f%% of one core) %s\n", "worst-case CPU", secs, secs / 4.0 * 100.0, secs < 4.0 * 0.7 ? "ok" : "HEAVY");
    ok &= sane("worst-case levels", L, R);
    Synth d; d.prepare(sr); defaults(v); d.setParams(v);
    const auto t1 = std::chrono::steady_clock::now();
    run(d, L, R, sr, 4.0, 120.0, {48, 55, 60, 64, 67, 72}, -1, false);
    const double s2 = std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count();
    printf("%-34s 6-note chord, default patch: %.0f%% of one core\n", "typical CPU", s2 / 4.0 * 100.0);
  }

  { // Loudness sanity: default patch, single note and chord.
    Synth s; s.prepare(sr); defaults(v); s.setParams(v);
    run(s, L, R, sr, 2.0, 120.0, {48}, -1); ok &= sane("default patch, one note", L, R);
    Synth c; c.prepare(sr); defaults(v); c.setParams(v);
    run(c, L, R, sr, 2.0, 120.0, {48, 55, 60, 64, 67}, -1); ok &= sane("default patch, 5-note chord", L, R);
  }

  // ------------------------------------------------------------------ granular
  const GranSample builtin = makeBuiltinSample();
  GranSample halves; halves.rate = 44100.f; halves.name = "halves"; halves.data.resize(44100 * 4);   // 2 s of 200 Hz, then 2 s of 2000 Hz
  for (size_t i = 0; i < halves.data.size(); ++i) { const double tt = (double)i / 44100.0; halves.data[i] = (float)(0.8 * std::sin(2.0 * 3.14159265358979 * (tt < 2.0 ? 200.0 * tt : 2000.0 * tt))); }
  halves.computePeaks();
  GranSample tone; tone.rate = 44100.f; tone.name = "220"; tone.data.resize(44100 * 2);
  for (size_t i = 0; i < tone.data.size(); ++i) tone.data[i] = (float)(0.8 * std::sin(2.0 * 3.14159265358979 * 220.0 * (double)i / 44100.0));
  tone.computePeaks();
  auto granDefaults = [&]() { defaults(v); v[aLevel] = 0.f; v[bLevel] = 0.f; v[gLevel] = 1.f; v[gSpray] = 0.f; v[gJitter] = 0.f; v[env1S] = 1; v[env1A] = 0.002f;
                              v[fMix] = 0; v[chMix] = 0; v[dlMix] = 0; v[rvMix] = 0; v[drift] = 0; v[gSize] = 60; v[gDensity] = 40; v[m1Amt] = 0; };

  { // 10. Built-in sample is valid and the granular source makes sound with it.
    float pk = 0; bool fin = true; for (float x : builtin.data) { pk = std::max(pk, std::fabs(x)); if (!std::isfinite(x)) fin = false; }
    const bool good = fin && pk > 0.85f && pk <= 0.91f && builtin.peaks.size() == 1200;
    printf("%-34s %zu samples, peak %.2f %s\n", "built-in sample", builtin.data.size(), pk, good ? "ok" : "FAIL"); ok &= good;
    Synth s; s.prepare(sr); s.setSample(&builtin); granDefaults(); v[gPos] = 0.4f; s.setParams(v);
    run(s, L, R, sr, 2.0, 120.0, {60}, -1); ok &= sane("granular, built-in sample", L, R);
  }

  { // 11. Position selects which part of the sample is heard.
    auto cen = [&](float pos, float modAmt) {
      Synth s; s.prepare(sr); s.setSample(&halves); granDefaults(); v[gPos] = pos;
      if (modAmt != 0.f) { v[m1Src] = SrcVelocity; v[m1Dst] = DstPosG; v[m1Amt] = modAmt; }
      s.setParams(v); run(s, L, R, sr, 1.0, 120.0, {60}, -1); return centroidHz(L, sr / 4, sr);
    };
    const double lo = cen(0.25f, 0.f), hi = cen(0.75f, 0.f), modded = cen(0.05f, 1.0f);
    const bool good = hi > lo * 4.0, good2 = modded > lo * 4.0;
    printf("%-34s centroid pos0.25=%.0f Hz pos0.75=%.0f Hz %s\n", "granular position", lo, hi, good ? "ok" : "FAIL");
    printf("%-34s centroid unmodulated=%.0f Hz modulated=%.0f Hz %s\n", "mod matrix -> G Position", lo, modded, good2 ? "ok" : "FAIL"); ok &= good && good2;
  }

  { // 12. Key tracking: a sample of 220 Hz with Root = A3 (57) plays 220 Hz for A3 and 440 Hz for A4.
    auto peakHz = [&](int note) {
      Synth s; s.prepare(sr); s.setSample(&tone); granDefaults(); v[gPos] = 0.5f; v[gRoot] = 57; v[gDensity] = 80; v[gSize] = 80; v[gSpray] = 0.03f; v[gJitter] = 0.8f;
      s.setParams(v); run(s, L, R, sr, 1.5, 120.0, {note}, -1);
      const int N = 32768; std::vector<Cd> X((size_t)N); const size_t off = sr / 2;
      for (int n = 0; n < N; ++n) { const double w = 0.5 - 0.5 * std::cos(2.0 * 3.14159265358979 * n / N); X[(size_t)n] = Cd(L[off + (size_t)n] * w, 0); }
      fftInPlace(X, false); int best = 1; double be = 0; for (int k = 20; k < N / 2; ++k) { const double e = std::norm(X[(size_t)k]); if (e > be) { be = e; best = k; } }
      return best * (double)sr / N;
    };
    const double f57 = peakHz(57), f69 = peakHz(69), f45 = peakHz(45);
    const bool good = std::fabs(f57 - 220.0) < 13.0 && std::fabs(f69 - 440.0) < 26.0 && std::fabs(f45 - 110.0) < 7.0;
    printf("%-34s A3->%.0f Hz  A4->%.0f Hz  A2->%.0f Hz %s\n", "granular key tracking", f57, f69, f45, good ? "ok" : "FAIL"); ok &= good;
  }

  { // 13. Scan moves the position through the sample over time (low half first, high half later).
    Synth s; s.prepare(sr); s.setSample(&halves); granDefaults(); v[gPos] = 0.0f; v[gScan] = 1.0f; s.setParams(v);
    run(s, L, R, sr, 3.4, 120.0, {60}, -1);
    const double early = centroidHz(L, (size_t)(0.2 * sr), sr), late = centroidHz(L, (size_t)(2.6 * sr), sr);
    const bool good = late > early * 4.0;
    printf("%-34s centroid early=%.0f Hz late=%.0f Hz %s\n", "granular scan", early, late, good ? "ok" : "FAIL"); ok &= good;
  }

  { // 14. Extreme grain settings never blow up.
    bool all = true; int count = 0;
    for (int win = 0; win < 4; ++win) for (int rev = 0; rev < 2; ++rev) for (int sz = 0; sz < 2; ++sz) for (int dn = 0; dn < 2; ++dn) for (int pt = 0; pt < 2; ++pt) {
      Synth s; s.prepare(sr); s.setSample(&builtin); granDefaults();
      v[gShape] = (float)win; v[gReverse] = rev ? 1.f : 0.3f; v[gSize] = sz ? 500.f : 5.f; v[gDensity] = dn ? 200.f : 1.f; v[gPitch] = pt ? 24.f : -24.f;
      v[gPitchRnd] = 1.f; v[gSpray] = 1.f; v[gJitter] = 1.f; v[gScan] = pt ? 2.f : -2.f; v[fType] = (float)(count % 6); v[res] = 0.6f; v[gWidth] = 1.f;
      s.setParams(v); run(s, L, R, sr, 0.5, 120.0, {36, 60, 84}, 0.4);
      bool good = true; for (size_t i = 0; i < L.size(); ++i) if (!std::isfinite(L[i]) || !std::isfinite(R[i]) || std::fabs(L[i]) > 1.001f || std::fabs(R[i]) > 1.001f) good = false;
      if (!good) { printf("  failed: window %d reverse %d size %d density %d pitch %d\n", win, rev, sz, dn, pt); all = false; }
      ++count;
    }
    printf("%-34s %d combinations %s\n", "granular extreme settings", count, all ? "ok" : "FAIL"); ok &= all;
  }

  { // 15. Switching samples while playing is safe, and an empty sample is silent rather than a crash.
    Synth s; s.prepare(sr); s.setSample(&builtin); granDefaults(); s.setParams(v);
    s.noteOn(60, 0.8f); std::vector<float> a(4800), b(4800);
    for (int i = 0; i < 20; ++i) { s.setSample(i % 3 == 0 ? &halves : (i % 3 == 1 ? &tone : &builtin)); s.render(a.data(), b.data(), 4800); }
    GranSample empty; s.setSample(&empty); s.render(a.data(), b.data(), 4800); s.setSample(nullptr); s.render(a.data(), b.data(), 4800);
    bool fin = true; for (float x : a) if (!std::isfinite(x)) fin = false;
    printf("%-34s %s\n", "sample swap / empty sample", fin ? "ok" : "FAIL"); ok &= fin;
  }

  { // 16. Granular worst case: 16 voices, 200 grains/s of 500 ms (capped at 24 live grains per voice), ladder filter, effects.
    Synth s; s.prepare(sr); s.setSample(&builtin); granDefaults(); v[gDensity] = 200; v[gSize] = 500; v[aLevel] = 0.5f; v[aUni] = 4; v[chMix] = 0.3f; v[rvMix] = 0.3f; v[dlMix] = 0.2f; v[fMix] = 1; s.setParams(v);
    std::vector<int> sixteen; for (int i = 0; i < 16; ++i) sixteen.push_back(36 + i * 3);
    const auto t0 = std::chrono::steady_clock::now();
    run(s, L, R, sr, 4.0, 120.0, sixteen, -1, false);
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("%-34s 4.0 s of audio in %.2f s (%.0f%% of one core) %s\n", "granular worst-case CPU", secs, secs / 4.0 * 100.0, secs < 4.0 * 0.7 ? "ok" : "HEAVY");
    ok &= sane("granular worst-case levels", L, R);
    Synth q; q.prepare(sr); q.setSample(&builtin); granDefaults(); q.setParams(v);
    const auto t1 = std::chrono::steady_clock::now(); run(q, L, R, sr, 4.0, 120.0, {48, 55, 60, 64, 67}, -1, false);
    printf("%-34s 5-note chord: %.0f%% of one core\n", "granular typical CPU", std::chrono::duration<double>(std::chrono::steady_clock::now() - t1).count() / 4.0 * 100.0);
  }

  { // Loudness: granular at default density/size should sit in the same range as the wavetable oscillator.
    Synth g; g.prepare(sr); g.setSample(&builtin); granDefaults(); v[gSpray] = 0.1f; v[gJitter] = 0.3f; g.setParams(v);
    run(g, L, R, sr, 2.0, 120.0, {60}, -1); const double gr = rmsOf(L, sr / 2, 2 * (size_t)sr);
    Synth w; w.prepare(sr); defaults(v); v[chMix] = 0; v[dlMix] = 0; v[rvMix] = 0; w.setParams(v);
    run(w, L, R, sr, 2.0, 120.0, {60}, -1); const double wr = rmsOf(L, sr / 2, 2 * (size_t)sr);
    const bool good = gr > wr * 0.25 && gr < wr * 4.0;
    printf("%-34s granular rms=%.4f wavetable rms=%.4f %s\n", "granular vs wavetable loudness", gr, wr, good ? "ok" : "FAIL"); ok &= good;
  }

  { // demo: granular cloud on the built-in sample, scanning slowly, wide and washed out
    Synth s; s.prepare(sr); s.setSample(&builtin); granDefaults();
    v[aLevel] = 0.f; v[gLevel] = 0.5f; v[gPos] = 0.1f; v[gScan] = 0.12f; v[gSize] = 140; v[gDensity] = 30; v[gSpray] = 0.25f; v[gJitter] = 0.5f; v[gPitchRnd] = 0.15f; v[gWidth] = 1; v[gReverse] = 0.2f;
    v[subLevel] = 0.15f; v[env1A] = 1.2f; v[env1S] = 0.9f; v[env1R] = 3.f; v[cutoff] = 3800; v[chMix] = 0.3f; v[dlMix] = 0.2f; v[dlDiv] = 3; v[rvMix] = 0.3f; v[rvSize] = 0.8f;
    s.setParams(v); run(s, L, R, sr, 11.0, 100.0, {45, 52, 57, 64}, 7.5);
    ok &= sane("demo granular cloud", L, R); writeWav("/home/claude/Wavecrest/Tests/demo_granular.wav", L, R, sr);
  }

  { // demos: a wide evolving pad and a plucky lead using the wavetable morph + FM
    Synth s; s.prepare(sr); defaults(v);
    v[aWave] = 2; v[aPos] = 0.3f; v[aUni] = 6; v[aDet] = 0.35f; v[aWidth] = 1; v[bWave] = 1; v[bPos] = 0.4f; v[bOct] = 1; v[bLevel] = 0.35f; v[bUni] = 3; v[bWidth] = 0.8f;
    v[subLevel] = 0.2f; v[cutoff] = 2400; v[res] = 0.2f; v[env1A] = 0.9f; v[env1D] = 1.5f; v[env1S] = 0.8f; v[env1R] = 2.5f;
    v[m1Amt] = 0.25f; v[env2A] = 1.2f;
    v[m2Src] = 4; v[m2Dst] = 1; v[m2Amt] = 0.5f; v[lfo2Rate] = 0.25f;
    v[m3Src] = 3; v[m3Dst] = 11; v[m3Amt] = 0.12f; v[lfo1Rate] = 0.2f;
    v[chMix] = 0.45f; v[phMix] = 0.3f; v[dlMix] = 0.3f; v[dlDiv] = 3; v[rvMix] = 0.4f; v[rvSize] = 0.85f;
    s.setParams(v); run(s, L, R, sr, 9.0, 100.0, {45, 52, 57, 60, 64}, 6.0);
    ok &= sane("demo pad", L, R); writeWav("/home/claude/Wavecrest/Tests/demo_pad.wav", L, R, sr);

    Synth p; p.prepare(sr); defaults(v);
    v[aWave] = 3; v[aPos] = 0.45f; v[aUni] = 3; v[aDet] = 0.25f; v[bWave] = 0; v[bPos] = 0.35f; v[bLevel] = 0.5f; v[bWarp] = 1; v[bWarpAmt] = 0.5f; v[bUni] = 1;
    v[env1A] = 0.002f; v[env1D] = 0.35f; v[env1S] = 0.0f; v[env1R] = 0.25f; v[env2D] = 0.25f; v[cutoff] = 1800; v[m1Amt] = 0.6f; v[res] = 0.3f;
    v[m2Src] = 1; v[m2Dst] = 1; v[m2Amt] = -0.6f;   // env 2 sweeps the FM table position down
    v[dsMix] = 0.25f; v[dsDrive] = 0.35f; v[dlMix] = 0.3f; v[dlDiv] = 3; v[rvMix] = 0.2f; v[chMix] = 0.3f; v[volume] = 1.0f;
    p.setParams(v);
    const int total = sr * 8; L.assign((size_t)total, 0.f); R.assign((size_t)total, 0.f); p.setBpm(118);
    const int notes[8] = {57, 60, 64, 67, 69, 67, 64, 60}; int pos = 0;
    while (pos < total) {
      const int n = std::min(256, total - pos);
      const int step = (int)((double)pos / ((double)sr * 60.0 / 118.0 / 2.0)), prevStep = pos == 0 ? -1 : (int)((double)(pos - 1) / ((double)sr * 60.0 / 118.0 / 2.0));
      if (step != prevStep) { p.noteOn(notes[step % 8], 0.85f); p.noteOff(notes[(step + 7) % 8]); }
      p.render(L.data() + pos, R.data() + pos, n); pos += n;
    }
    ok &= sane("demo pluck", L, R); writeWav("/home/claude/Wavecrest/Tests/demo_pluck.wav", L, R, sr);
  }

  printf(ok ? "ALL OK\n" : "FAILED\n");
  return ok ? 0 : 1;
}
