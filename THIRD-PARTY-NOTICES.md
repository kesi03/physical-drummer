# Third-party notices

## VIBE FM SDK

`physical-drummer/sdk/` is a vendored copy of the VIBE FM SDK, Copyright 2026 Sven Trogus (zvenson), licensed under the Apache License, Version 2.0. The full license and NOTICE are in `sdk/LICENSE`, `sdk/NOTICE`, `sdk/sdk/LICENSE` and `sdk/sdk/NOTICE`, and are included in the packaged firmware under `licenses/`.

The display fonts in the SDK are glyph bitmaps rendered from Archivo and Roboto Condensed / JetBrains Mono, licensed under the SIL Open Font License 1.1; see `sdk/sdk/LICENSE-FONTS`, included under `licenses/` in the package.

## Sound and DSP

Nutcracker Celesta contains **no sample ROMs, impulse responses or third-party sound data**. All sound is generated in `firmware/physical-drummer/celesta.c`: eight two-pole metal-mode resonators per voice, a half-sine hammer pulse with noise and click, a wooden body resonator, tremolo, a four-comb/two-allpass room and a soft limiter. The modal-resonator design and the local sine polynomial were informed by the public-domain physical-modelling literature and the sibling VIBE FM apps; no third-party source code, presets or recordings are copied into this app.

The built-in demo is the **CELESTA** part of Tchaikovsky's *Dance of the Sugar Plum Fairy* (public domain), taken from the MIDI arrangement supplied with the app. Only the extracted note data ships (in `firmware/physical-drummer/demo_data.h`); no MIDI file or audio recording is included. `tools/make_demo.py` reproduces the note table from the source MIDI.

## Artwork

`firmware/physical-drummer/icon.png` and `docs/card.png` are generated from original geometry by `tools/make_icon.py` using only the Python standard library at build/documentation time. No third-party image assets are shipped.
