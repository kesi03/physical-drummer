# Physical Drummer – Vibe FM firmware

A physical-modelling percussion workstation: Rock / Jazz / Brush kits, Latin, Wood and
Metal percussion, Salsa, Orchestral and Folk kits, plus Steel Drum, Handpan, Tongue Drum,
Marimba, Vibraphone, Tubular Bells, Glockenspiel and Xylophone. Everything is synthesised
from physical models. There are no samples and no impulse responses.

## Build

1. Put this folder next to `examples/` in your clone of
   https://github.com/Vibe-FM-SDK/vibe-fm-sdk (the folder name is the firmware id).
2. `sh tools/build.sh physical-drummer`
3. `node tools/vibe-check.mjs build/physical-drummer.wasm`
4. Drop `build/physical-drummer.wasm` on https://play.thefirmwarehub.com/ or the
   `.zip` on VIBE FM VST. Add a 16:9 `icon.png` next to `firmware.json`.

On Windows, `pwsh -File scripts/build.ps1` wraps the same build and packaging steps.

## Files

If your `build.sh` expects the source to be named after the folder, rename `main.c` to
`physical-drummer.c`; nothing inside refers to the file name.

| file | job |
|---|---|
| `main.c` | the firmware (the Vibe layer): parameters, note queue, events, audio, device UI, demo, patch glue |
| `patch_manager.h/.c` | persistent patch library on the Vibe store: index, factory synthesis, user patch files, current-patch reference |
| `patch_migration.h/.c` | patch file version steps (reject newer, migrate older) |
| `physical_drummer_impl.h` | engine: instrument tables, voices, render |
| `physical_drummer.h` | public engine API |
| `pd_geometry.h` | physical geometry → synthesis parameters (drums, metals, cymbals) |
| `pd_math.h` | sin/exp/tanh/noise without libc |
| `envelope.h` `karplus.h` `modal.h` `body_models.h` `cymbal_bank.h` `reverb.h` | DSP blocks |
| `presets.h` | program names, pad maps, root notes, default control sets |
| `editor/index.html` | custom Editor page (SDK 16): program picker, pads / keyboard, sliders, tone preview |

Everything is header-only and included by the one `.c` file, because the SDK
builds one file and has no libc. The two exceptions are `patch_manager.c` and
`patch_migration.c`: `build.sh` compiles every `.c` file in the folder, and
the manager is pure store/data code (it deliberately does not include
`physical_drummer_impl.h`, whose static engine state must exist once).

## The device UI

The display has six pages. **PRESETS** is the start page.

### PRESETS (start page)

- First shows the three categories (**Drum Kits · Percussion · Keys**) with patch
  counts. **DATA** / **ENC B** / **F2 / F4** / **LEFT / RIGHT** choose a category,
  **ENTER / DATA push** opens it, then the same controls turn through that
  category's patches (factory first, then yours). **RETURN** steps back up to the
  category choice.
- The sixteen pads **play pads on every page** — they never drive the preset
  browser. On the PRESETS page they play the loaded patch's pads (or a scale
  from its root note in a keyboard patch), exactly as elsewhere.
- Tapping a category or preset row on the display selects it (preset rows also
  audition); tapping a tab opens that page.
- The DATA / ENC B rings show position within the category (or the category
  itself at the top level).

### PADS (pad designer)

The seventh page (after OUTPUT; reach it with **ENC A** / **F1** cycling or by
tapping its tab — there is no K key for it) edits the loaded patch's pads on
the device itself. Pressing a pad still plays it, and also selects it for
editing. Two views, switched with **F2 / F4** (or LEFT/RIGHT, PREV/NEXT):

- **Instrument** — Pad (which pad), Instrument (type, shown by real name),
  Freq, Ensemble.
- **Tweak** — P1, P2, Pan, Level (what P1/P2 mean depends on the instrument
  type, as in the Editor's Drum Designer).

Turn an encoder (or DATA/FOCUS) to change a value; edits apply automatically
when you select another pad, load/save/export, or leave the page — then
**F6** saves them into the patch as usual. Geometry and physical‑cymbal
values set in the Editor are synced through and preserved by device edits;
their detailed controls stay in the Editor.

### VOICE, BODY, SPACE, KEYS, OUTPUT

Four value cards per page, one per encoder:

| page | encoders 1–4 |
|---|---|
| VOICE | Brightness · Decay · Hardness · Metallic |
| BODY | Body · Body Q · Tune · Humanize |
| SPACE | Reverb · Space · Width · Master |
| KEYS | Octave · Transpose · Tune · Humanize |
| OUTPUT | Master · Reverb · Space · Width |

**FOCUS** walks these controls on the DATA wheel: turn DATA to move, **ENTER** to edit,
turn DATA to change the value, **ENTER** again to leave editing. A value can also be
tapped or dragged on the display. The four encoder rings show the current values, and
the FOCUS frame is drawn in the page colour.

### Global controls

| control | action |
|---|---|
| **K1–K6** | PRESETS · VOICE · BODY · SPACE · KEYS · OUTPUT |
| **ENC A** | change page |
| **ENC B** | step category/patch (works on every page) |
| **ENC 1–4** | the four values of the open page |
| **F1** | next page |
| **F2 / F4** | previous / next category or patch |
| **F3 / PLAY** | start or stop the built-in demo groove |
| **F5 / HOME / MENU** | controls overview; close it the same way |
| **F6** | save the current patch (a factory patch saves as your copy; SHIFT+F6 exports a `.pd` file, see Patches) |
| **RETURN** | back to PRESETS (again: up to the category choice) |
| **REC / STOP** | panic: stop the demo and silence all voices |

The demo is a two-bar 120 BPM groove that loops until stopped. In a pitched program it
is transposed onto that program's root note. Its hits light the device pads and the
Editor pads/titles exactly like incoming MIDI (preset auditions do too).

## Patches (persistent)

Patches are organised in three **categories** — **Drum Kits** (Rock, Jazz,
Brush), **Percussion** (Latin, Wood, Metal, Salsa, Orchestral, Folk) and
**Keys** (the eight pitched instruments). On the device the PRESETS page first
chooses a category (DATA / ENC B / F2 / F4 / LEFT / RIGHT, pads 1–3, or a tap;
ENTER opens it), then a patch in it; stepping elsewhere stays within the
loaded patch's category. RETURN steps back up to the category choice. The
Editor's program picker uses the same three groups.

There are two patch types in each category:

1. **Factory patches** — the seventeen programs above, compiled into the
   firmware. Read-only; they cannot be overwritten or deleted. Their category
   comes from the program.
2. **User patches** — your edited copies, in the Vibe store, up to 64.
   **A copy keeps its source's category**; move a patch by changing its
   category dropdown in the Editor patch panel, or choose the category when
   Saving As there.

A patch is one program's complete working state: the base factory program, its
category, the twelve Voice/Body/Space values, master and octave, and the
sixteen designed pad slots with their drum and cymbal geometry. The PRESETS
list shows factory and user patches of the category together (user rows in
green) and scrolls when the category outgrows the page. Turning a control or
designing a pad marks the patch **[Modified]** next to its name in the header.

- **Load** — step to it, tap it, tap a factory program in the Editor, or use
  the patch panel's LOAD. Loading replaces the working state wholesale.
- **Save (F6, the SAVE button, Editor SAVE)** — a user patch overwrites its
  own file. A factory patch cannot be overwritten, so this performs Save As:
  it stores "<Program> Copy" (then "Copy 2", "Copy 3", …) and makes the copy
  current.
- **Save As / Rename / Duplicate / Delete** — in the Editor's patch panel
  (section 01, under the program picker) and as DUPLICATE/DELETE buttons on
  the PRESET card. Duplicate copies the stored patch (the working state when
  it is the loaded, dirty patch) under a "Copy" name with a fresh id.
  Rename changes only the name. Delete is user patches only; deleting the
  loaded patch falls back to its factory base.
- **Restore** — the last loaded patch (`meta/current_patch.txt`: `factory:<slug>`
  or `user:user_NNN`) is restored at start-up, falling back to the Rock Kit.
  The old flat autosave (`physical-drummer-state`, all parameters) is still
  written on every save and overlaid at start-up, so a state saved by a
  pre-patch firmware — or edits to a factory patch the host saved — comes
  back exactly, showing as that factory patch **[Modified]**.
- **Autosave** — on `VIBE_EV_SAVE` (the host saving its project) a dirty user
  patch is overwritten; a dirty factory patch saves as a copy (once — the copy
  is then current); a clean factory patch only refreshes the flat autosave.
- **Import / Export (files)** — two equivalent file forms: a readable
  **JSON preset** in the Editor (a plain object — name, program, category,
  controls, master/octave, and the 16 pads with kind/freq/p1/p2/pan/gain,
  ensemble, name and geometry/cymbal data; edit it in any text editor).
  Every exported pad carries a name: its custom title if it has one,
  otherwise the instrument it's set to (GM/factory‑kit/physical match, or
  the factory pad name) — the binary `.pd` format stores only custom
  titles (empty = derived name). The binary **`.pd`** store format is v4;
  v1–v3 import too.
  **Export** in the Editor simply opens a dialog with the preset as JSON
  ready to copy (per‑patch EXPORT JSON converts that patch's stored bytes;
  EXPORT JSON (CURRENT) builds it from the working state) — copy it and save
  as `<name>.json`. The **EXPORT .PD card button** and **SHIFT+F6** on the device
  write the binary `<name>.pd` to `VIBE FM/physical-drummer/` on the host's
  writable media source (SD card / USB stick / the plugin's folder) and post
  the bytes to the Editor as a `.pd` download too. Exporting the loaded,
  dirty patch exports the working state; exporting any other patch exports
  its stored form (factory patches export as their factory defaults).
  **Import** by dropping a `.pd` file onto the plugin/browser window, with
  the Editor's IMPORT FILE picker (`.json` presets are applied to the working
  state and saved as a new patch under the file's name/category; `.pd` files
  upload as before), or the IMPORT card action after a drop:
  the file is parsed, migrated and cleaned like a store read, added as a new
  user patch (name deduped to “Copy” style, category and uuid kept), and
  loaded straight away. Corrupt, oversize or newer‑version files are refused
  with IMPORT FAILED and change nothing. Media writes are chunked and paced
  (hosts may answer “not yet” while flushing — export retries instead of
  failing, and reports the result to the Editor); if the host has no writable
  folder yet, export asks it to let you pick one (**PICK MEDIA FOLDER**) and
  finishes by itself once a folder is picked, however long that takes — the
  Editor copy dialog works regardless. If the picked folder is not writable the
  export fails fast with **NO WRITABLE FOLDER** instead of retrying silently
  (the web player's picked folder may be read‑only; the Editor copy dialog, or
  the host's own export‑folder setting, is the way then). In the web player
  the Editor iframe is sandboxed, which blocks blob‑URL downloads
  (“Not allowed to load local resource: blob:…”) — Editor export therefore
  makes no download attempt at all: it just opens the content in a dialog
  to copy/save by hand.
  Exports land in
  `<picked folder>/VIBE FM/physical-drummer/<name>.pd`.

Storage layout in the firmware's own Vibe store space:

```text
patches/user_001.pd ...   PDPatch files, versioned (magic 'PDPP', v3; v1/v2 migrate in)
meta/current_patch.txt    last loaded patch reference
physical-drummer-state    legacy flat autosave (still written, see above)
```

Nothing user-made is ever compiled into the firmware, so **user patches
survive firmware updates** untouched; factory patches may change between
releases. The file format is self-contained (no pointers — instrument slots
store plain kind/freq/p1/p2/pan/gain plus geometry arrays, and every patch
carries a permanent 16-byte uuid, generated per slot on this device) with a
checksum over all fields; corrupt or newer-version files are skipped, older
ones migrate in `patch_migration.c`. That shape is also what a future
import/export through `vibe_media_*` will carry. On a host without
`vibe_store_list` (SDK 3) the library simply starts empty and patches still
save and load by id.

When a patch loads, the firmware also posts its 16 pad designs to the Editor,
so the pad grid, titles and designers follow the loaded copy — a copy shares
its base program with the original preset, and without this the Editor kept
presenting the factory preset's pads.

Device pads always play the loaded patch's pads, on every page including
PRESETS — they are never used for browsing (on the PADS page a press also
selects that pad for editing). Selecting a program in the Editor
loads that factory patch, then re-sends the Editor's stored pad designs for
it, as before — Save to keep them in a patch of your own.

Pads themselves can be re-voiced per patch: in the Editor (§02, above the pad
grid) select a pad, choose from the instrument picker — **every GM drum**
(notes 35–81), **every factory-kit pad sound**, the **Physical Designer
presets** (geometry drums, metals, cymbals, percussion) and the raw designer
voices, grouped and never filtered (an instrument already used elsewhere
stays selectable) — and press **SET PAD INSTRUMENT**. The pad of your working
copy becomes that instrument and the grid shows it by name; tweak it further
in the Drum/Physical designers. Factory defaults are never touched — the
choice only sticks when you Save the copy (or a new patch) that carries it.
The pad also answers the GM notes its base kit links it to, like any designed
pad. You can also give a pad your own name: the Physical Designer's **Pad
title** field names the instrument you build there, and the title is stored
in the patch (format v4) and shown on the pad grid in place of the derived
instrument name.

Every pad also has an **Ensemble** amount (Drum Designer and Physical
Designer mix sections, 0–1): above zero, one hit becomes a whole section
playing in unison — 2 to 16 players (scaling with the amount) staggered by
up to ~12 ms with small tuning, level and pan differences, so a single
snare turns into a marching corps. It works on any pad instrument (set it
on a snare pad, a rimshot, a rim/cymbal — anywhere), and is stored per pad
in the patch.

The help screen lists every control group. Pad LEDs show pad activity on
every page.

## The engine

- **Two flows.** `VIBE_PARALLEL_AUDIO;` is in. Control events (notes, buttons, encoder
  turns, host automation) run on the control flow; only `vibe_on_audio` calls the
  engine. Notes cross through a single-writer ring, parameters are 32-bit atomics.
- **No libc.** `memset` / `rand` / `sinf` / `expf` / `tanh` are replaced by `pd_math.h`.
- **Times are T60 seconds** (envelopes, modal decay, Karplus), so the sound is the same
  at 44.1 / 48 / 96 kHz. Modal modes are two-pole resonators, no `sinf` per sample.
- **Kicks** are a pitch-swept sine plus shell resonance. **Toms, congas, bongos and
  woods** use Karplus-Strong. **Congas and bongos** add a membrane model: three partials
  with their own ring times, a pitch drop at the strike and a band-passed noise slap
  through the shell resonance.
- **Cymbals and hats** are a noise wash plus non-harmonic ring modes with a stick
  transient. The ride has a longer-ringing "ping" band. Closed and pedal hats choke the
  open hat.
- **Geometry drums and metals** derive pitch, body resonance, decay, brightness, attack,
  body Q and the first three modes from shape, material, size, wall thickness, tension,
  damping and strike position. A snare-wire control adds a broadband buzz.
- **Physical cymbals** derive their spec from diameter, thickness, alloy, profile
  (hi-hat / crash / ride / splash / china), bell size, wash and strike point.
- **Voice handling:** note → instrument mapping for every program, humanize, velocity to
  hardness, voice stealing, body resonators, a small stereo room and a soft limiter.
- Tune is ±12 st. Octave and Transpose affect the pitched keyboard programs; the drum
  kits follow General MIDI.

## MIDI mapping

In the pad programs (Rock / Jazz / Brush / Latin / Wood / Metal / Salsa / Orchestral / Folk):

- **Notes 35–81 are General MIDI percussion**, so a GM drum track plays correctly:
  35/36 kick, 37 side stick, 38/40 snare, 39 clap, 41–50 toms (low floor to high),
  42/44 closed and pedal hat (they choke the open hat), 46 open hat, 49/57 crash,
  51/59 ride, 52 china, 53 ride bell, 54 tambourine, 55 splash, 56 cowbell, 58 vibraslap,
  60/61 bongos, 62–64 congas, 65/66 timbales, 67/68 agogo, 69 cabasa, 70 maracas,
  73/74 guiro, 75 claves, 76/77 wood blocks, 80/81 triangle. Whistles (71/72) and cuica
  (78/79) have their own voices.
- **Wood Perc** answers the drum notes with wooden voices (kick = cajon bass, snare =
  cajon slap, side stick = cajon tap, toms = slit drums and wood blocks); every other GM
  note sounds as above.
- **Salsa** is a Latin percussion set. Its 16 pads are tumba, conga, quinto, conga slap,
  conga mute, bongo hi / low, timbale hi / low, paila, cascara, campana, clave, guiro and
  maracas / cabasa. For GM input it differs from the other programs only where a Latin
  part would not use the drum sound: 37 side stick = cascara, 38 / 40 snare = timbale rim
  shot hi / low, 53 ride bell = bongo bell, 56 cowbell = campana.
- **Orchestral** is a concert-percussion set: timpani 1–4, bass drum, snare, field drum,
  gong, tam-tam, suspended cymbal, piatti, finger cymbals, triangle, tubular bells,
  sleigh bells and castanets. GM input keeps the General MIDI voices above.
- **Folk** is a traditional hand and body percussion set. Its 16 pads are bodhrán, bones,
  spoons, tambourine, washboard, Jew's harp, wood block, claves, castanets, tabor, cajón,
  cowbell, triangle, rattle, dulcimer hammers and foot stomp board. For GM input the drum
  notes become folk voices (kick = stomp board, snare = bodhrán, hats = tambourine,
  toms = tabor, crash = tambourine, ride = bones, and so on); the rest of the GM range
  maps onto the nearest folk instrument.
- **Notes 84–99 are the 16-pad layout** of the current program, the same instruments the
  device pads and the Editor grid play.
- Notes outside those ranges are silent.
- Keyboard programs (Steel Drum … Xylophone) play any note as a pitch.

## Device pads and keys

- **Pads play pads on every page**, including PRESETS: the sixteen pads of the
  loaded patch, or a scale from its root note in a keyboard program. Preset
  browsing is DATA/ENC/F‑keys/touch rows only.
- **Keys / MIDI** play the kit, or the keyboard programs as pitched instruments. Octave
  and Transpose apply to the pitched programs.
- `VIBE_EV_NOTE` is enabled with `VIBE_NOTES | VIBE_NOTES_OWN_OCTAVE`; the firmware
  applies its own octave and transpose.
- Hosts that still send `VIBE_EV_KEY` fall back to note 36 + key.

## Editor page (`editor/index.html`)

The Editor uses the firmware's parameter ids (`program`, `brightness`, `decay`,
`hardness`, `metallic`, `body`, `body_q`, `humanize`, `tune`, `reverb`, `space`,
`width`, `octave`, `transpose`, `master`), so DAW automation and the page stay in step.

The page is organised into top tabs: **Presets** (the 17-program picker in its
three categories, plus the patch library: current patch, SAVE / SAVE AS, and
per-patch LOAD / RENAME / DUPLICATE / DELETE / EXPORT JSON for your user
patches), **Pads** (a 16-pad grid or a 25-key keyboard that follows the
program, with the pad designers and instrument picker), **GM** (the General
MIDI drum map as pad tiles, 16 per page with a Prev/Next pager; pad programs
only), and **Effects** (the Voice / Body / Space / Keys & output sliders,
PROGRAM DEFAULTS from the `PD_DEFAULTS` table, and a tone preview drawn from
the modal tables). Computer keys play the pads and keys.

Pad and GM tiles show the instrument images from the Physical Drummer tool
(`editor/images/`, the tool's `assets/percussion` set): factory pads by
program, GM-assigned pads by their GM instrument. Incoming MIDI lights the
matching pad on the device and in the Editor (pad-layout notes, GM‑linked
pads, and keyboard offsets), and the GM tile for that note; on the device each
pad flashes in its own colour (fading as the flash decays).

It loads `vibe-editor.js` like the other editor pages; copy that file from
`examples/example-synth/editor/` if your build does not add it. Pad and key clicks use a
feature-detected note call (`vibe.noteOn` / `vibe.note`); if your host names it
differently, change `sendNote()` at the top of the script.

## Drum Designer (Editor)

Select a pad in the Editor's pad grid and press **EDIT PAD**. The dialog is the
low-level editor: pick a voice type (kick, snare, clap, hats, cymbal, drum skin, wood,
metal / bar, shaker, membrane drum, guiro, whistle, cuica or a geometry drum), then edit
that type's own controls (pitch, ring or decay, brightness, material, type, ...), plus
Pan and Level. For a geometry drum it also exposes the physical inputs and shows the
derived pitch, body, decay, brightness, attack, Q, slap, wire noise and modes. Changes
play live through the firmware, so you hear them on the pad.

**COPY INSTRUMENT** copies one pad's settings as text (a C line and a JSON line);
**COPY WHOLE KIT** copies all 16 pads, the current Voice / Body / Space controls and the
kit name. **IMPORT PASTE** loads a copied design back; designs are kept in the browser
between sessions where storage is available.

How it works: extra parameters at the end of the parameter list (group `DESIGNER`)
replace one pad of the pad layout (notes 84-99) with the designed instrument.
In the standard (generic) editor the discrete choices — program, pad,
instrument type, geometry material/shape and cymbal profile/alloy — are
dropdowns showing their real names; the continuous physical values (sizes,
tensions, levels…) stay knobs/sliders, as they should:
`dz_commit`, `dz_prog`, `dz_pad`, `dz_kind`, `dz_freq`, `dz_p1`, `dz_p2`, `dz_pan`,
`dz_level`, the geometry set (`dz_w`, `dz_h`, `dz_d`, `dz_wall`, `dz_tension`,
`dz_damp`, `dz_strike`, `dz_wires`, `dz_material`, `dz_shape`) and the physical-cymbal
set (`dz_cym_profile`, `dz_cym_material`, `dz_cym_diam`, `dz_cym_thick`, `dz_cym_bell`,
`dz_cym_wash`, `dz_cym_strike`).

The parameters are added at the end, so existing ids did not move. The audio flow sees a
whole design entry because `kind` is written last. Designs are part of the saved state.

## Physical Designer (Editor)

Select a pad and press **PHYSICAL** for the geometric editor. It uses the same live,
per-pad design store as the Drum Designer but asks for the instrument instead of the
synthesis numbers:

- **Drums** – kick, snare, deep snare, rack / floor tom, timbale, conga, bongo, djembe,
  cajon, frame drum.
- **Cymbals** – hi-hat closed / open, crash, thin crash, ride, dry ride, splash, china.
- **Metals** – cowbell, triangle, agogo, steel drum, handpan, glockenspiel, marimba,
  vibraphone, bell, crotale, slit drum.
- **Percussion** – shaker, cabasa, maracas, guiro, cuica, whistle, claves, wood blocks,
  hand clap, slit drum. These map onto the existing low-level voices.
- **Custom** – opens the low-level Drum Designer for anything the physical presets do not
  cover.

Each preset fills in the controls; the derived readout shows what the firmware will
calculate, and Mix adds Pan / Level. Drums and metals edit shape, material, width /
height / depth, wall thickness, tension, damping, strike position and snare wires.
Cymbals edit profile, alloy, diameter, thickness, bell, wash and strike point.
Percussion edits size, damping, strike and material. **AUDITION** plays the sound,
**RESET TO DEFAULTS** restores the selected preset, **ORIGINAL SOUND** removes the pad's
design, and **LOW-LEVEL EDIT** jumps to the Drum Designer.

## Tests

`firmware/physical-drummer/wasmtest.json` drives a headless render of the start page,
DATA preset stepping, pad selection, page navigation, FOCUS editing, the demo, help,
save, touch input and a played key:

```sh
mkdir -p build/wasmtest
node sdk/tools/wasmtest.mjs sdk/build/physical-drummer.wasm \
  firmware/physical-drummer/wasmtest.json build/wasmtest
```

The script writes the PNG screenshots and `audio.wav` into `build/wasmtest`.

`firmware/physical-drummer/patchtest.json` + `patchtest2.json` test persistence
over a restart: run 1 tweaks Brightness, designs a geometry pad (the `dz_*`
parameters), saves with F6 (a "Rock Kit Copy" user patch) and steps away and
back; run 2 starts from the same store directory (`patchtest-store`, next to
the scripts) and must come up on the copy, clean, at 0.65 — verify with
`user_001.pd` next to it as well:

```sh
node sdk/tools/wasmtest.mjs sdk/build/physical-drummer.wasm \
  firmware/physical-drummer/patchtest.json build/patchtest1
node sdk/tools/wasmtest.mjs sdk/build/physical-drummer.wasm \
  firmware/physical-drummer/patchtest2.json build/patchtest2
```

The manager itself has a host test (the Vibe store stubbed in-memory):
create/read/rename/duplicate/delete, checksum corruption, version rejection
and migration, copy naming.

```sh
zig cc tools/patch_manager_test.c \
  firmware/physical-drummer/patch_manager.c \
  firmware/physical-drummer/patch_migration.c \
  -I sdk/sdk/include -I firmware/physical-drummer \
  -o build/patch-manager-test.exe
build/patch-manager-test.exe
```

The Editor page has a headless check (`tools/editor-pads-check.mjs`): it boots
the real page script in Node with a stub DOM/bridge, feeds it the messages a
loaded user copy produces, and asserts the pad grid title, edited marks and
designer context follow the copy rather than its factory base program
(run from the repo root: `node tools/editor-pads-check.mjs`).

`tools/gm-pad-check.mjs` drives the built firmware itself through the SDK
editor inbox and media host: GM pad assignment (0x70), Save As with a
category (0x63), set-category (0x67), media export (0x71), bytes-only export
(0x76), dropped-file import and upload import (0x73/0x74), checking the stored patch files, the
exported media file and the posted patch list (run after building:
`node tools/gm-pad-check.mjs`).

## SDK notes

The firmware is compiled and tested against the vendored SDK headers in `sdk/`, including
FOCUS (`vf_*`), pad / button LEDs, Editor cards and controls, touch, state storage and
`VIBE_PARALLEL_AUDIO`. It reports parameter changes with `vibe_param_set`, so host
automation and the Editor page follow the device.
