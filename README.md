# OBI-WAN

A VIBE FM firmware: a clean-room, OB-X-inspired analog polysynth with 80 original curated patches and FX scenes.

It is **not** OB-Xd or OB-Xf, contains no code or presets from either, and does not host either plugin. It speaks the familiar OB control language — two oscillators, noise, unison, sync, cross modulation, a multimode two-/four-pole filter, two ADSRs, LFO, velocity, glide and per-voice stereo variation — in original C built for the VIBE FM SDK.

## What ships

- 12-voice polyphony, up to three detuned layers per note
- Saw / triangle / pulse / square oscillators, oscillator sync, ring-style cross modulation, noise
- Multimode filter: 2- or 4-pole low-pass / high-pass, resonance, contour amount, key tracking
- Independent amplifier and contour ADSRs, LFO with four shapes and four destinations, vibrato, portamento
- Post-FX rack adapted from `bar-fly`: saturation, compressor, 3-band EQ, auto-wah, phaser, stereo chorus, tremolo / auto-pan, rotary, tape / ping-pong echo, room / hall / plate reverb, bitcrush, tone and limiter
- 80 original patches across BASS / BRASS / PAD / LEAD / KEYS / STRING, each with its own FX scene
- Cinematic dark 480 × 320 display with amber controls, a blue-blade accent and six pages (SOUND · ENV · LFO · FX · BANK · HELP), FOCUS, pads, encoders and MIDI learn-friendly parameters
- Star Wars-inspired custom Editor page with a patch grid, parameter groups, a two-octave piano keyboard, device display and status bridge — the firmware is fully playable without it

## Repository layout

```
firmware/obi-wan/          the firmware: main.c, synth.c, fx.c, generated patch header, editor page, manifest
patches/ob-x-bank.json       canonical patch bank (parameter order, defaults, groups, 80 patches)
tools/make_patches.py        generates the patch header and editor/patches.generated.js
tools/make_icon.py            generates firmware/obi-wan/icon.png (stdlib only)
sdk/                         vendored VIBE FM SDK (Apache-2.0), pinned in scripts/fetch-sdk.sh
scripts/build.ps1            Windows build entry point
scripts/fetch-sdk.sh         CI SDK fetch / pin
.github/workflows/build.yml  build, vibe-check and scripted render
```

## Build

Requirements: Zig 0.13.0, Node.js 24, Python 3.

```powershell
python tools/make_patches.py
python tools/make_icon.py
.\scripts\build.ps1
```

That produces `sdk/build/obi-wan.wasm` and `sdk/build/obi-wan.zip`. Drop the zip onto the VIBE FM VST window, or load the folder in the emulator.

On Linux / macOS:

```sh
python3 tools/make_patches.py
python3 tools/make_icon.py
sh sdk/tools/build.sh ../firmware/obi-wan
```

## Validate

```sh
node sdk/tools/vibe-check.mjs sdk/build/obi-wan.wasm --manifest firmware/obi-wan/firmware.json --seconds 5
node sdk/tools/wasmtest.mjs sdk/build/obi-wan.wasm firmware/obi-wan/wasmtest.json sdk/build/obi-wan-test
python3 sdk/tools/emulator.py
```

## Playing it

- **Keys / MIDI / DAW notes** play the synth; up to 12 voices.
- **Pads 1–16** select patches on the current bank page; **F5** cycles A–E for patches 1–80.
- **F1 / F2** previous / next patch, **F3** random, **F4** initialise, **F6** panic.
- **K1–K6** choose SOUND · ENV · LFO · FX · BANK · HELP.
- **Encoders 1–4** turn the four values shown; **A / B** step through that page's values; **DATA** steps through patches when FOCUS is off.
- **HOME** shows what every control does; **ENTER held** opens FOCUS so DATA + ENTER reaches every control; **RETURN** goes back to SOUND.

The editor's patch grid and parameter groups are extras — the hardware display and controls do everything.

## Patch bank

`patches/ob-x-bank.json` is the single source of truth. It lists the stable parameter order, defaults, Editor groups and sparse per-patch overrides. Regenerate the C header and the Editor's patch list after editing it:

```sh
python tools/make_patches.py
```

The generator also writes `firmware/obi-wan/editor/patches.generated.js`, so the custom Editor page always lists every patch even if a host caps parameter-menu choices.

Parameter ids in the generated enum are stable; do not rename them once a firmware has shipped, because DAW automation refers to the exported parameter ids.

## Licensing and attribution

- Firmware engine, patch bank, editor page and icon: Apache-2.0, Copyright 2026 keste.
- FX rack adapted from `bar-fly`'s Apache-2.0 rack by keste; see `NOTICE.txt`.
- VIBE FM SDK: Apache-2.0, Copyright 2026 Sven Trogus (zvenson), vendored under `sdk/`.
- OB-Xd and OB-Xf are separate projects by their respective authors. This project is unaffiliated with them and contains none of their source code or preset data.

"VIBE FM" is a trademark; this project is built with the VIBE FM SDK and is not endorsed by its owners.
