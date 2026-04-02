# Fugue for Workshop Computer

A two-channel harmonic deviation sequencer for the [Music Thing Modular Workshop Computer](https://github.com/TomWhitwell/Workshop_Computer), ported from the [SignalFunctionSet](https://signalfunctionset.com) VCV Rack plugin.

Fugue generates evolving counterpoint from a single random melodic sequence. Two independent voices read the same 8-step sequence but can wander harmonically according to their own controls, producing intertwined melodies that share a common origin but gradually diverge.

## Hardware Controls

| Control | Function |
|---------|----------|
| **Main knob** | Sequence length (1–8 steps) |
| **X knob** | Wander amount for voice A (0% = faithful, 100% = full deviation) |
| **Y knob** | Wander amount for voice B |
| **Switch Down** | Momentary — generate a new random sequence |
| **Switch Up** | Latched — octave shift (+1V on both CV outputs) |
| **Pulse In 1** | Clock for voice A |
| **Pulse In 2** | Clock for voice B (cascades from A when unpatched) |
| **CV In 1** | Wander CV offset for voice A (adds to X knob) |
| **CV In 2** | Wander CV offset for voice B (adds to Y knob) |
| **CV Out 1** | 1V/oct pitch, voice A |
| **CV Out 2** | 1V/oct pitch, voice B |
| **Pulse Out 1** | Gate, voice A |
| **Pulse Out 2** | Gate, voice B |
| **LEDs** | Step position indicators (left column = A, right column = B) |

## How It Works

### The Sequence

Eight pitch values define a base melody, quantized to the selected root note and scale (default: C minor pentatonic). Both voices read from this shared sequence. Each voice has its own clock input and can traverse the sequence at a different rate.

### Wander

Each voice has a Wander control that determines how far it strays from the base sequence. At 0%, the voice plays the sequence faithfully. As Wander increases, the voice begins choosing harmonically related notes: first chord tones (3rds, 5ths), then extensions (7ths, 9ths), then increasingly colorful substitutions.

### Harmonic Lock

When enabled (the default), each voice considers what the other is currently playing before choosing its deviation. It generates three candidate notes and picks the one most consonant with the other voice. This creates a soft harmonic gravity where the voices negotiate without being rigidly locked.

### Clock Cascade

When nothing is patched into Pulse In 2, voice B receives the same clock as voice A. Once a cable is connected to Pulse In 2 and a rising edge is detected, voice B becomes independent — enabling polyrhythmic effects.

## Web Configuration

Fugue includes a browser-based configuration interface accessible via USB MIDI SysEx (WebMIDI). The web page can be hosted anywhere (e.g., `signalfunctionset.com/fugue/config`) — it's a single static HTML file with no backend.

### Web-configurable parameters

| Parameter | Default | Options |
|-----------|---------|---------|
| Root note | C | C through B |
| Scale | Pentatonic Minor | Major, Natural Minor, Harmonic Minor, Melodic Minor, Dorian, Phrygian, Lydian, Mixolydian, Locrian, Penta Major, Penta Minor, Chromatic |
| Fader range | 1V (1 octave) | 1V, 2V, 5V |
| Harmonic Lock | On | On / Off |
| Slew | 0% | 0–100% (adaptive portamento) |
| Gate pattern A | All on | Per-step toggles |
| Gate pattern B | All on | Per-step toggles |
| Sequence seed | Switch | Fixed seed or use switch to randomize |
| Audio In 1 mode | Reset | Reset, Randomize, Slew, Fader Range |
| Audio In 2 mode | Randomize | Reset, Randomize, Slew, Fader Range |

The web interface also shows live hardware state (knob positions, switch state) for diagnostics.

## Building

### Prerequisites

- [Raspberry Pi Pico SDK](https://github.com/raspberrypi/pico-sdk)
- ARM GNU Toolchain (arm-none-eabi-gcc)
- CMake 3.13+

### Quick Build

```bash
./build.sh
```

The build script automatically downloads the Pico SDK, ARM toolchain, and [ComputerCard](https://github.com/TomWhitwell/Workshop_Computer) library into `deps/` if not already present.

Output: `build/fugue.uf2`

### Flashing

1. Hold **BOOTSEL** on the Pico while connecting USB
2. Drag `fugue.uf2` onto the `RPI-RP2` drive
3. Module starts automatically

## Architecture

| File | Purpose |
|------|---------|
| `main.cpp` | ComputerCard integration, knob/switch/clock handling, WebMIDI SysEx |
| `fugue_core.h` | Standalone DSP engine — scale quantization, harmonic deviation, consonance scoring, adaptive slew |
| `web/index.html` | Browser-based configuration UI (static HTML/JS, no build step) |
| `tusb_config.h` | TinyUSB configuration for USB MIDI device |
| `usb_descriptors.c` | USB device descriptors |
| `build.sh` | One-step build script with dependency management |

The DSP core (`fugue_core.h`) has zero platform dependencies and can be reused in other contexts.

## License

MIT
