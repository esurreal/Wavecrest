# Wavecrest

An original wavetable synthesizer: VST3 plugin (Windows/Mac/Linux), AU (Mac) and Standalone app.
Built around the same kind of architecture as modern wavetable synths, but it is its own design. It has its own
wavetables, sounds and interface, and is not affiliated with any other product.

## Features
- **Two wavetable oscillators.** Eight generated tables (Basic Shapes, Spectral Saw, Vowels, FM Glass, Organ, PWM,
  Partial Sweep, Metal), each with 32 frames you morph through with Position. A live display shows the current frame.
  Tables are band-limited at every pitch (10 mip levels per frame), so they stay clean up the keyboard.
- **Warp modes** per oscillator: Bend, Sync, Mirror, Quantize, Pinch, FM (from the other oscillator), Fold
- **Unison** up to 8 voices per oscillator: detune, blend, stereo width, start phase and randomisation
- **Granular source:** plays a sample as a cloud of grains. Load any WAV/AIFF/FLAC (up to 30 s; drop a file on the
  window or use Load Sample). Controls: Position, Size, Density, Spray, Scan (moves through the sample over time,
  negative = backwards), Pitch, Pitch Rand, Reverse, Jitter, Stereo, four grain windows, Key Track and Root Note. A built-in
  vowel-pad sample is used until you load one. Position and Level are also modulation destinations.
- Sub oscillator (sine/triangle/square/saw) and coloured noise; each source can be routed through the filter or bypass it
- **Filter:** Ladder LP 24, LP 12, HP 12, BP 12, Notch, Comb, with drive, key tracking and dry/wet mix
- 3 envelopes (Env 1 = amp, Env 2 and 3 = modulation), 4 LFOs (7 shapes, tempo sync, retrigger or free-running)
- **10-slot modulation matrix**: 10 sources (Env 2/3, LFOs, velocity, key, mod wheel, random) to 17 destinations
- 16 voices (each with up to 24 live grains), poly or mono with glide, pitch bend, mod wheel, sustain pedal and a Hold switch (handy with only a mouse)
- Effects: distortion (tube, soft, hard, wavefold, bitcrush), chorus, phaser, tempo-synced ping-pong delay, reverb, 3-band EQ

## Build (Windows, via GitHub - no local tools needed)
1. Create a new GitHub repository and upload the contents of this folder (so `CMakeLists.txt` is at the top level).
2. If the hidden `.github` folder did not upload: Actions tab > "set up a workflow yourself", paste the contents of
   `.github/workflows/build-windows.yml`, commit.
3. Wait for the green check, then download **Wavecrest-Windows** from the run page.

## Build locally
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

## Layout
- `Source/Tables.h` - wavetable generator (add a table by adding a case in `makeFrame`)
- `Source/Params.h` - the single parameter table; the UI is generated from it
- `Source/Engine.h` - the DSP engine, no JUCE dependency
- `Source/PluginProcessor.*`, `Source/PluginEditor.*` - JUCE wrapper and UI
- `Tests/wave_test.cpp` - offline tests: `g++ -std=c++17 -O2 Tests/wave_test.cpp -o t && ./t`

## Known limits
- Warp modes (especially Sync) are not fully band-limited, so very high notes can alias a little with strong warping
- The granular sample is mono (stereo files are mixed down) and is remembered in your project by file path, not embedded:
  if you move the project to another computer, load the sample again
- No user wavetable import, preset browser or factory presets yet
