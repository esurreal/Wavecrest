#pragma once
// Parameter table for Wavecrest.
// X(id, name, group, kind, min, max, default, skew, choices)
//   kind 0 = float, 1 = choice ("A|B|C", default = index), 2 = integer

namespace rev {

#define WC_WAVES   "Basic Shapes|Spectral Saw|Vowels|FM Glass|Organ|PWM|Partial Sweep|Metal"
#define WC_WARPS   "None|Bend|Sync|Mirror|Quantize|Pinch|FM (from other)|Fold"
#define WC_FILTERS "Ladder LP 24|LP 12|HP 12|BP 12|Notch|Comb"
#define WC_LFOSHAPES "Sine|Triangle|Saw Up|Saw Down|Square|Sample & Hold|Smooth Random"
#define WC_DIVS    "4 Bars|2 Bars|1 Bar|1/2|1/4|1/8|1/16|1/32|1/4T|1/8T|1/16T|1/4D|1/8D|1/16D"
#define WC_DLYDIV  "1/2|1/4D|1/4|1/8D|1/8|1/8T|1/16D|1/16"
#define WC_MODSRC  "None|Env 2|Env 3|LFO 1|LFO 2|LFO 3|LFO 4|Velocity|Key Track|Mod Wheel|Random"
#define WC_MODDST  "None|A Position|A Warp|A Pitch|A Level|B Position|B Warp|B Pitch|B Level|Sub Level|Noise Level|Cutoff|Resonance|Drive|Pitch (all)|Amp|Unison Detune|Pan|G Position|G Level"
#define WC_DISTS   "Tube|Soft Clip|Hard Clip|Wavefold|Bitcrush"

// 15 parameters per oscillator, always in this order (the engine indexes them by offset).
#define WC_OSC(X, n, grp, wave, pos, warp, warpAmt, oct, semi, fine, lvl, pan, uni, det, blend, width, phase, rnd) \
  X(n##Wave,    "Table",    grp, 1, 0, 0, wave, 1, WC_WAVES) \
  X(n##Pos,     "Position", grp, 0, 0, 1, pos, 1, "") \
  X(n##Warp,    "Warp",     grp, 1, 0, 0, warp, 1, WC_WARPS) \
  X(n##WarpAmt, "Warp Amt", grp, 0, 0, 1, warpAmt, 1, "") \
  X(n##Oct,     "Octave",   grp, 2, -3, 3, oct, 1, "") \
  X(n##Semi,    "Semi",     grp, 2, -12, 12, semi, 1, "") \
  X(n##Fine,    "Fine",     grp, 0, -100, 100, fine, 1, "") \
  X(n##Level,   "Level",    grp, 0, 0, 1, lvl, 1, "") \
  X(n##Pan,     "Pan",      grp, 0, -1, 1, pan, 1, "") \
  X(n##Uni,     "Unison",   grp, 2, 1, 8, uni, 1, "") \
  X(n##Det,     "Detune",   grp, 0, 0, 1, det, 1, "") \
  X(n##Blend,   "Blend",    grp, 0, 0, 1, blend, 1, "") \
  X(n##Width,   "Stereo",   grp, 0, 0, 1, width, 1, "") \
  X(n##Phase,   "Phase",    grp, 0, 0, 1, phase, 1, "") \
  X(n##Rand,    "Rand",     grp, 0, 0, 1, rnd, 1, "")

// 4 parameters per envelope: attack, decay, sustain, release.
#define WC_ENV(X, n, grp, aa, dd, ss, rr) \
  X(n##A, "Attack",  grp, 0, 0.001, 10, aa, 0.3, "") \
  X(n##D, "Decay",   grp, 0, 0.001, 10, dd, 0.3, "") \
  X(n##S, "Sustain", grp, 0, 0, 1, ss, 1, "") \
  X(n##R, "Release", grp, 0, 0.005, 10, rr, 0.3, "")

// 5 parameters per LFO.
#define WC_LFO(X, n, grp, shape, rate, sync, div, retrig) \
  X(n##Shape, "Shape",    grp, 1, 0, 0, shape, 1, WC_LFOSHAPES) \
  X(n##Rate,  "Rate",     grp, 0, 0.05, 40, rate, 0.4, "") \
  X(n##Sync,  "Sync",     grp, 1, 0, 0, sync, 1, "Off|On") \
  X(n##Div,   "Division", grp, 1, 0, 0, div, 1, WC_DIVS) \
  X(n##Retrig,"Trigger",  grp, 1, 0, 0, retrig, 1, "Retrigger|Free")

// 3 parameters per modulation slot.
#define WC_MOD(X, n, grp, src, dst, amt) \
  X(m##n##Src, #n " Source", grp, 1, 0, 0, src, 1, WC_MODSRC) \
  X(m##n##Dst, #n " Dest",   grp, 1, 0, 0, dst, 1, WC_MODDST) \
  X(m##n##Amt, #n " Amount", grp, 0, -1, 1, amt, 1, "")

#define REV_PARAMS(X) \
  WC_OSC(X, a, "Oscillator A", 1, 0.55, 0, 0.0, 0, 0, 0, 0.8, 0, 3, 0.3, 0.8, 0.7, 0, 0.5) \
  WC_OSC(X, b, "Oscillator B", 0, 0.0,  0, 0.0, -1, 0, 6, 0.0, 0, 1, 0.2, 0.8, 0.5, 0, 0.5) \
  /* Granular source: plays the loaded sample as a cloud of grains (the built-in sample is used until you load one) */ \
  X(gLevel,    "Level",      "Granular", 0, 0, 1, 0.0, 1, "") \
  X(gPos,      "Position",   "Granular", 0, 0, 1, 0.25, 1, "") \
  X(gSize,     "Size (ms)",  "Granular", 0, 5, 500, 90, 0.4, "") \
  X(gDensity,  "Density",    "Granular", 0, 1, 200, 25, 0.4, "") \
  X(gSpray,    "Spray",      "Granular", 0, 0, 1, 0.1, 1, "") \
  X(gScan,     "Scan",       "Granular", 0, -2, 2, 0, 1, "") \
  X(gPitch,    "Pitch",      "Granular", 0, -24, 24, 0, 1, "") \
  X(gPitchRnd, "Pitch Rand", "Granular", 0, 0, 1, 0, 1, "") \
  X(gReverse,  "Reverse",    "Granular", 0, 0, 1, 0, 1, "") \
  X(gJitter,   "Jitter",     "Granular", 0, 0, 1, 0.3, 1, "") \
  X(gWidth,    "Stereo",     "Granular", 0, 0, 1, 0.7, 1, "") \
  X(gShape,    "Window",     "Granular", 1, 0, 0, 0, 1, "Hann|Triangle|Flat Top|Gauss") \
  X(gKey,      "Key Track",  "Granular", 1, 0, 0, 1, 1, "Off|On") \
  X(gRoot,     "Root Note",  "Granular", 2, 24, 96, 60, 1, "") \
  X(gIn,       "Filter In",  "Granular", 1, 0, 0, 1, 1, "Bypass|Filter") \
  /* Sub / noise */ \
  X(subShape, "Sub Shape", "Sub / Noise", 1, 0, 0, 0, 1, "Sine|Triangle|Square|Saw") \
  X(subOct,   "Sub Octave","Sub / Noise", 2, -2, 0, -1, 1, "") \
  X(subLevel, "Sub Level", "Sub / Noise", 0, 0, 1, 0.0, 1, "") \
  X(nzLevel,  "Noise",     "Sub / Noise", 0, 0, 1, 0.0, 1, "") \
  X(nzColor,  "Color",     "Sub / Noise", 0, 0, 1, 0.8, 1, "") \
  /* Filter */ \
  X(fType,    "Type",      "Filter", 1, 0, 0, 0, 1, WC_FILTERS) \
  X(cutoff,   "Cutoff",    "Filter", 0, 20, 20000, 3500, 0.3, "") \
  X(res,      "Resonance", "Filter", 0, 0, 1, 0.15, 1, "") \
  X(drive,    "Drive",     "Filter", 0, 0, 1, 0.1, 1, "") \
  X(keyTrack, "Key Track", "Filter", 0, 0, 1, 0.4, 1, "") \
  X(fMix,     "Mix",       "Filter", 0, 0, 1, 1, 1, "") \
  X(fInA,     "Osc A In",  "Filter", 1, 0, 0, 1, 1, "Bypass|Filter") \
  X(fInB,     "Osc B In",  "Filter", 1, 0, 0, 1, 1, "Bypass|Filter") \
  X(fInS,     "Sub/Noise In","Filter", 1, 0, 0, 1, 1, "Bypass|Filter") \
  /* Envelopes: 1 = amp, 2 and 3 are mod sources */ \
  WC_ENV(X, env1, "Env 1 (Amp)", 0.004, 0.4, 0.7, 0.3) \
  WC_ENV(X, env2, "Env 2", 0.003, 0.5, 0.2, 0.3) \
  WC_ENV(X, env3, "Env 3", 0.5, 1.0, 1.0, 0.5) \
  /* LFOs */ \
  WC_LFO(X, lfo1, "LFO 1", 0, 3.0, 0, 4, 0) \
  WC_LFO(X, lfo2, "LFO 2", 1, 0.4, 0, 4, 0) \
  WC_LFO(X, lfo3, "LFO 3", 5, 2.0, 1, 5, 0) \
  WC_LFO(X, lfo4, "LFO 4", 6, 1.0, 0, 4, 1) \
  /* Mod matrix */ \
  WC_MOD(X, 1,  "Mod Matrix 1-5", 1, 11, 0.35) \
  WC_MOD(X, 2,  "Mod Matrix 1-5", 3, 1, 0.0) \
  WC_MOD(X, 3,  "Mod Matrix 1-5", 9, 11, 0.0) \
  WC_MOD(X, 4,  "Mod Matrix 1-5", 7, 15, 0.0) \
  WC_MOD(X, 5,  "Mod Matrix 1-5", 4, 17, 0.0) \
  WC_MOD(X, 6,  "Mod Matrix 6-10", 0, 0, 0.0) \
  WC_MOD(X, 7,  "Mod Matrix 6-10", 0, 0, 0.0) \
  WC_MOD(X, 8,  "Mod Matrix 6-10", 0, 0, 0.0) \
  WC_MOD(X, 9,  "Mod Matrix 6-10", 0, 0, 0.0) \
  WC_MOD(X, 10, "Mod Matrix 6-10", 0, 0, 0.0) \
  /* Voice */ \
  X(voiceMode, "Mode",       "Voice", 1, 0, 0, 0, 1, "Poly|Mono") \
  X(glide,     "Glide",      "Voice", 0, 0, 3, 0, 0.4, "") \
  X(bendRange, "Bend Range", "Voice", 2, 0, 24, 2, 1, "") \
  X(drift,     "Drift",      "Voice", 0, 0, 1, 0.15, 1, "") \
  X(hold,      "Hold",       "Voice", 1, 0, 0, 0, 1, "Off|On") \
  X(volume,    "Volume",     "Voice", 0, 0, 1, 0.7, 1, "") \
  /* Effects (fixed order: distortion, chorus, phaser, delay, reverb, EQ) */ \
  X(dsType,  "Type",  "Distortion", 1, 0, 0, 0, 1, WC_DISTS) \
  X(dsDrive, "Drive", "Distortion", 0, 0, 1, 0.3, 1, "") \
  X(dsTone,  "Tone",  "Distortion", 0, 200, 20000, 12000, 0.3, "") \
  X(dsMix,   "Mix",   "Distortion", 0, 0, 1, 0, 1, "") \
  X(chRate,  "Rate",  "Chorus", 0, 0.1, 5, 0.6, 0.5, "") \
  X(chDepth, "Depth", "Chorus", 0, 0, 1, 0.5, 1, "") \
  X(chMix,   "Mix",   "Chorus", 0, 0, 1, 0.2, 1, "") \
  X(phRate,  "Rate",     "Phaser", 0, 0.05, 8, 0.4, 0.5, "") \
  X(phDepth, "Depth",    "Phaser", 0, 0, 1, 0.7, 1, "") \
  X(phFb,    "Feedback", "Phaser", 0, 0, 0.9, 0.4, 1, "") \
  X(phMix,   "Mix",      "Phaser", 0, 0, 1, 0, 1, "") \
  X(dlMix,  "Mix",      "Delay", 0, 0, 1, 0.12, 1, "") \
  X(dlSync, "Sync",     "Delay", 1, 0, 0, 1, 1, "Off|On") \
  X(dlDiv,  "Division", "Delay", 1, 0, 0, 4, 1, WC_DLYDIV) \
  X(dlTime, "Time",     "Delay", 0, 0.02, 1.5, 0.35, 0.5, "") \
  X(dlFb,   "Feedback", "Delay", 0, 0, 0.95, 0.35, 1, "") \
  X(rvMix,  "Mix",  "Reverb", 0, 0, 1, 0.15, 1, "") \
  X(rvSize, "Size", "Reverb", 0, 0, 1, 0.6, 1, "") \
  X(rvDamp, "Damp", "Reverb", 0, 0, 1, 0.5, 1, "") \
  X(eqLow,     "Low",       "EQ", 0, -12, 12, 0, 1, "") \
  X(eqMid,     "Mid",       "EQ", 0, -12, 12, 0, 1, "") \
  X(eqMidFreq, "Mid Freq",  "EQ", 0, 200, 8000, 1000, 0.4, "") \
  X(eqHigh,    "High",      "EQ", 0, -12, 12, 0, 1, "")

#define REV_X_ENUM(id, ...) id,
enum ParamId { REV_PARAMS(REV_X_ENUM) numParams };
#undef REV_X_ENUM

struct ParamDef {
  const char* id; const char* name; const char* group;
  int kind; float mn, mx, def, skew; const char* choices;
};

#define REV_X_DEF(id, name, grp, kind, mn, mx, df, sk, ch) \
  { #id, name, grp, kind, (float)(mn), (float)(mx), (float)(df), (float)(sk), ch },
inline const ParamDef* paramTable() {
  static const ParamDef t[] = { REV_PARAMS(REV_X_DEF) };
  return t;
}
#undef REV_X_DEF

// Offsets inside the repeated blocks.
constexpr int kOscStride = bWave - aWave;   // 15
constexpr int kLfoStride = 5;
constexpr int kModStride = 3;
constexpr int kNumMods = 10;
constexpr int kEnvStride = 4;

enum ModSrc { SrcNone, SrcEnv2, SrcEnv3, SrcLfo1, SrcLfo2, SrcLfo3, SrcLfo4, SrcVelocity, SrcKey, SrcWheel, SrcRandom, numModSrc };
enum ModDst { DstNone, DstPosA, DstWarpA, DstPitchA, DstLevelA, DstPosB, DstWarpB, DstPitchB, DstLevelB,
              DstSub, DstNoise, DstCutoff, DstRes, DstDrive, DstPitchAll, DstAmp, DstDetune, DstPan, DstPosG, DstLevelG, numModDst };

} // namespace rev
