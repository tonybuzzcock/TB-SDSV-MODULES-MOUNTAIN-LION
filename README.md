# TB SDSV Modules (Mountain Lion)

A VST 2.4 **instrument** of the **Simmons SDS-V** drum modules for **Mac OS X 10.8.5 Mountain Lion**
(64-bit Intel), for Pro Tools 11 through Blue Cat PatchWork. Drop it on an instrument track and play it
from MIDI or an existing MIDI drum file. The panel is an original design laid out like an SDS-V rack,
with the TB electronic logo. For personal use; the modern Mac version is in `TB-SDSV-MODULES-2026-MAC`
and the stand-alone drum machine in `TB-SDSV-DRUM-MACHINE-MOUNTAIN-LION`.

## Install

1. Actions → latest successful run → Artifacts → **TB-SDSV-MODULES-MOUNTAIN-LION-vst** → download.
2. Unzip it twice, then copy **TB SDSV Modules.vst** to `/Library/Audio/Plug-Ins/VST/`.
3. In Pro Tools, put Blue Cat PatchWork on an instrument track, rescan and load **TB SDSV Modules**.

## The rack

Seven modules, left to right, on CH1–CH7 of the master panel:

| CH | Module | MIDI notes (General MIDI drum map) |
|---|---|---|
| 1 | **KICK** | 35, 36 |
| 2 | **SNARE** | 37, 38, 39, 40 |
| 3 | **HI HAT** (digital) | 42 closed, 46 open, 44 pedal (closes an open hat) |
| 4 | **TOM 1** | 48, 50 |
| 5 | **TOM 2** | 45, 47 |
| 6 | **TOM 3** | 41, 43 |
| 7 | **CYMBAL** (digital) | 49, 51, 52, 53, 55, 57, 59 |

Any MIDI channel. The velocity is how hard the pad is hit: louder and, as on the SDS-V, more bend.
Note Offs are ignored. Click a module's **trigger** LED to hear it without MIDI.

Each module, as on the real one:

- **trigger** LED (flashes with the module) and **factory(1)** LED.
- Four square **program** buttons: **1** factory (the internal trimmers), **2** the front knobs,
  **3** and **4** the two trimmer columns. The button in use lights red, and the LED over the knob
  column or trimmer column shows which program is playing.
- Knobs (program 2): **noise**, **tone**, **bend**, **decay**, **noise tone**, **click drum**.
- Trimmer columns 3 and 4: **noise, tone, bend, decay, bal, bal** (the two "bal" trimmers are noise
  tone and click drum).
- **HI HAT** and **CYMBAL**: the **sweep** switch (up / down), lit on its engaged side.

Master panel: **sens** and **vol** for each channel. SENS is how hard a hit has to be.

Plugin strip: **PITCH** and **PAN** for each module (internal trimmers on the real unit), then the
presets (SAVE, then a slot; type a name and press Return) and the readout.

## How it's modelled

- **Analogue modules (Kick, Snare, Toms):** a VCO (triangle rounded towards a sine) whose pitch starts
  high and bends down, a noise source through a simple filter (noise tone), tone and noise levels, a
  click from the pad impact, a VCF that opens on the hit and closes with the envelope, and a VCA with an
  exponential decay. The VCO restarts on every hit.
- **Digital modules (Hi Hat, Cymbal)**, after the Simmonsmuseum article "SDSV cymbal goes SDS7": no
  triangle oscillator. A 4K × 8 EPROM (2732) holds a metallic waveform, read by CD4516 counters clocked
  by a 555, with a 4013 flipping the direction so it loops forward and backward. The loop runs all the
  time; it is not restarted by a hit, only gated by the VCF and VCA, so decays reach about 5 seconds.
  The bend sweeps the 555 clock, up or down by the sweep switch. The real EPROM data isn't published,
  so the table is built to the article's description: a short 8-bit slice of a metallic, cymbal-like
  wave with bright noise.

No schematic of the analogue modules was available, so these values are estimates, to be tuned by ear
(all in `Source/DSP/SDSV.cpp`):

| What | Value |
|---|---|
| Stock pitch | Kick 58 Hz, Snare 185 Hz, Tom 1/2/3 215/160/118 Hz; PITCH ±1 octave |
| Digital loop clock | 40 kHz × the PITCH trimmer (Hi Hat 1.0, Cymbal 0.72) |
| Decay ranges (to -60 dB) | Kick 0.1–2 s, Snare 0.06–1.2 s, Toms 0.08–2.5 s, Hi Hat 0.03–2 s, Cymbal 0.1–5 s |
| Closed hi hat | at most 60–160 ms |
| Bend | up to 2.2 octaves above the pitch (analogue), 1.6 octaves of sweep (digital), more on harder hits |
| Noise tone | 400 Hz to 12 kHz |
| Factory programs | the classic SDS-V sounds; programs 3 and 4 start as variations (more bend and longer; noisier and tighter) |

## Building

Every push to `main` builds and tests on GitHub Actions: Linux DSP, preset and plugin-host tests, then
on an Intel Mac the bundle is built for 10.8.5 (the build fails unless the binary declares 10.8.5 and
links only 10.8-era system libraries), loaded in a test host, and its panel opened offscreen and
clicked through. Panel screenshots go to the `gui-preview` branch.
GitHub has no 10.8 machines, so the first load on 10.8.5 is the real-world test.
