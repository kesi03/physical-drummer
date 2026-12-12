// Headless check of the Editor patch opcodes that carry categories and
// GM pad assignments (0x63 save-as + category, 0x67 set category,
// 0x70 pad = GM drum), file export/import (0x71 export to a media file
// + download bytes, dropped-file import, 0x73/0x74 upload import),
// driving the real firmware .wasm through the SDK editor inbox
// (vibe_wasm_editor_inbox / _data_in) with an in-memory store and the
// SDK's MediaHost. Run from the repo root after building:
//   pwsh -File scripts/build.ps1
//   node tools/gm-pad-check.mjs
import fs from 'fs';
import { MediaHost } from '../sdk/tools/media-host.mjs';

const wasmFile = 'sdk/build/physical-drummer.wasm';
const files = new Map();
const media = new MediaHost({ fw: 'physical-drummer', sources: { sd: { write: false, files: {} } } });
let closePendingOnce = true;
let appendPendingOnce = true;
let pickDraws = -1;
let pickGrantsWritable = true;
let pickDelayDraws = 900;
const dropQueue = [];
let inst;
const mem = () => inst.exports.memory.buffer;

inst = new WebAssembly.Instance(new WebAssembly.Module(fs.readFileSync(wasmFile)), {
  env: {
    vibe_host_store: (op, np, nl, dp, len) => {
      const name = Buffer.from(new Uint8Array(mem(), np, nl)).toString();
      const f = files.get(name);
      if (op === 0) { if (!f) return -1; const n = Math.min(len, f.length); new Uint8Array(mem(), dp, n).set(f.subarray(0, n)); return n; }
      if (op === 1) { files.set(name, Buffer.from(new Uint8Array(mem(), dp, len))); return 0; }
      if (op === 2) return f ? f.length : -1;
      if (op === 3) { if (!f) return -1; files.delete(name); return 0; }
      if (op === 4) {
        let n = 0;
        for (const k of [...files.keys()].sort()) {
          if (n + k.length + 1 > len) break;
          new Uint8Array(mem(), dp + n, k.length).set(Buffer.from(k));
          mem()[dp + n + k.length] = 10;
          n += k.length + 1;
        }
        return n;
      }
      if (op === 13) {   /* dropped files (SDK 14): i32 pad,x,y then the path */
        if (!dropQueue.length) return 0;
        const dv = new DataView(mem());
        dv.setInt32(dp, -1, true); dv.setInt32(dp + 4, -1, true); dv.setInt32(dp + 8, -1, true);
        const b = Buffer.from(dropQueue.shift() + '\0');
        new Uint8Array(mem(), dp + 12, b.length).set(b);
        return 1;
      }
      if (op === 15) { pickDraws = pickDelayDraws; return 1; }   /* folder pick asked; user takes a while to choose */
      if (op === 11 && appendPendingOnce) { appendPendingOnce = false; return -2; }          /* host still writing */
      if (op === 12 && closePendingOnce) { closePendingOnce = false; return -2; }   /* host still flushing */
      if (op >= 6) return media.store(op, mem(), np, nl, dp, len);
      return -1;
    }
  }
});
const e = inst.exports;
e.vibe_wasm_init(48000);

const posts = [];
function pump(blocks = 4) {
  for (let i = 0; i < blocks; i++) {
    e.vibe_wasm_audio(128, 0);
    e.vibe_wasm_draw();
    const out = e.vibe_wasm_editor_outbox ? e.vibe_wasm_editor_outbox() : 0;
    if (out) {
      const dv = new DataView(mem());
      const len = dv.getUint32(out, true);
      if (len > 0) {
        posts.push(Buffer.from(new Uint8Array(mem(), out + 4, len)).toString());
        dv.setUint32(out, 0, true);
      }
    }
    if (pickDraws > 0 && --pickDraws === 0) {
      media.src.get('sd').write = pickGrantsWritable;
      e.vibe_wasm_event(12, 0, 1, 1, 0);   // VIBE_EV_MEDIA / SOURCES: folder picked
    }
  }
}
function sendEditor(bytes) {
  const inbox = e.vibe_wasm_editor_inbox();
  new Uint8Array(mem(), inbox, bytes.length).set(bytes);
  e.vibe_wasm_editor_data_in(bytes.length);
  pump();
}
function event(type, id, down, value) {
  e.vibe_wasm_event(type, id, down, value ?? 0, 0);
  pump(2);
}

let fails = 0;
const check = (cond, msg) => { console.log((cond ? 'ok: ' : 'FAIL: ') + msg); if (!cond) fails++; };

pump(8);
check(posts.some((s) => s.startsWith('physical-drummer-pads|')), 'firmware posts pad designs at start-up');

// Assign GM 38 (acoustic snare) to pad 2, then SAVE (factory -> copy).
sendEditor([0x70, 2, 38]);
sendEditor([0x62]);
pump(4);
const pd = files.get('patches/user_001.pd');
check(!!pd, 'save-as created patches/user_001.pd');
if (pd) {
  // PDPatch layout: slots start at 132, each 24 bytes (kind u8 + 5 floats... kind byte then freq at +4)
  const slot2 = 132 + 2 * 24;
  const kind = pd[slot2];
  const freq = pd.readFloatLE(slot2 + 4);
  const pan = pd.readFloatLE(slot2 + 16);
  check(kind === 2, `pad 2 kind is K_SNARE (got ${kind})`);
  check(Math.abs(freq - 190) < 0.01 && Math.abs(pan - 0.05) < 0.001, `pad 2 is GM snare 190Hz pan .05 (got ${freq}/${pan})`);
  const cat = pd.readInt32LE(pd.length - 8 - 384 - 64);
  check(cat === 0, 'copy kept source category (Drum Kits)');
}

// Move the copy to Keys (0x67) and ask for the list (0x60).
posts.length = 0;
sendEditor([0x67, 17, 2]);
sendEditor([0x60]);
const list = posts.find((s) => s.startsWith('physical-drummer-patches|'));
check(!!list && list.includes('1:0:2:Rock Kit Copy'), `list carries category 2 (got: ${list || 'none'})`);
const pd2 = files.get('patches/user_001.pd');
check(pd2 && pd2.readInt32LE(pd2.length - 8 - 384 - 64) === 2, 'category persisted in the patch file');

// Custom pad title (0x75) + SAVE: stored in the patch file at padNames[2].
sendEditor([0x75, 2, ...Buffer.from('My Snare')]);
sendEditor([0x62]);
pump(4);
{
  const pd3 = files.get('patches/user_001.pd');
  const namesOff = pd3.length - 8 - 384 - 64 + 4;
  const nm = pd3.toString('latin1', namesOff + 2 * 24, namesOff + 3 * 24).split('\0')[0];
  check(nm === 'My Snare', `pad 2 custom title persisted (got '${nm}')`);
}

// Ensemble amount via the designer params (dz_* + dz_ens=41st param, commit=23):
// snare on pad 2 with full ensemble, then SAVE overwrites the copy.
function renderRms(blocks) {
  let sum = 0, n = 0;
  for (let b = 0; b < blocks; b++) {
    e.vibe_wasm_audio(128, 0);
    const io = new Float32Array(mem(), e.vibe_wasm_io(), 768);
    for (let i = 0; i < 128; i++) { sum += io[256 + i] * io[256 + i] + io[512 + i] * io[512 + i]; n += 2; }
  }
  return Math.sqrt(sum / n);
}
e.vibe_wasm_event(1, 2, 1, 0.9, 0); pump(2);
const rmsSingle = renderRms(30);
e.vibe_wasm_event(1, 2, 0, 0, 0); pump(40);
for (const [id, v] of [[15, 0], [16, 2], [17, 2], [18, 190], [20, 0.3], [21, 0.05], [22, 1], [41, 1], [23, 7]])
  event(10, id, 0, v);
e.vibe_wasm_event(1, 2, 1, 0.9, 0); pump(2);
const rmsEns = renderRms(30);
e.vibe_wasm_event(1, 2, 0, 0, 0);
check(rmsEns > rmsSingle * 1.25, `ensemble hit is denser than single (rms ${rmsSingle.toFixed(4)} -> ${rmsEns.toFixed(4)})`);
sendEditor([0x62]);
pump(4);
{
  const pd4 = files.get('patches/user_001.pd');
  const ensOff = pd4.length - 4 - 64;
  const ens2 = pd4.readFloatLE(ensOff + 2 * 4);
  check(Math.abs(ens2 - 1) < 0.001, `ensemble amount persisted on pad 2 (got ${ens2})`);
}

// Pad title survives save -> load another patch -> load back (pads post).
posts.length = 0;
sendEditor([0x61, 18]);
pump(10);
posts.length = 0;
sendEditor([0x61, 17]);
pump(20);
check(posts.some((s) => s.startsWith('physical-drummer-pads|') && s.includes(':My Snare:')),
  'pad title survives save + reload (firmware pads post)');

// Device PADS page: F1 x6 to the PADS page, change pad 0 to a snare via the
// designer staging, RETURN (auto-commit on leave), then SAVE overwrites user_001.
for (let i = 0; i < 6; i++) event(3, 0, 1, 0);
pump(6);
event(10, 16, 0, 0);    // dz_pad = 0 (staging was left on pad 2 by the ensemble test)
event(10, 17, 0, 2);    // dz_kind = snare
event(10, 18, 0, 190);  // dz_freq = 190
event(3, 16, 1, 0);     // RETURN -> PRESETS (draw commits the pad edit)
sendEditor([0x62]);
pump(4);
{
  const pd5 = files.get('patches/user_001.pd');
  check(pd5 && pd5[132] === 2 && Math.abs(pd5.readFloatLE(136) - 190) < 0.01,
    `device PADS edit committed on leave + saved (slot0 kind ${pd5 ? pd5[132] : '?'})`);
}

// Incoming MIDI note-on: firmware posts the activity for pad/GM flashing.
posts.length = 0;
event(9, 38, 1, 0.8);
pump(10);
check(posts.some((s) => s === 'physical-drummer-midi|1|38|102'),
  `MIDI note-on posts pad flash (got: ${posts.filter((x) => x.startsWith('physical-drummer-midi')).join('; ') || 'none'})`);

// Demo groove hits flash like incoming MIDI (audio-flow queue -> Editor post).
posts.length = 0;
event(3, 2, 1, 0);   // VB_F3: demo on
pump(120);
check(posts.some((s) => s.startsWith('physical-drummer-midi|0|36|')),
  `demo kick flashes pad 0 in the Editor (got: ${posts.filter((x) => x.startsWith('physical-drummer-midi')).slice(0, 3).join('; ') || 'none'})`);
event(3, 2, 1, 0);   // VB_F3: demo off
pump(20);

// Save As with an explicit name + Percussion category: [0x63, 1, ...name]
posts.length = 0;
sendEditor([0x63, 1, ...Buffer.from('Cat Test')]);
sendEditor([0x60]);
const list2 = posts.find((s) => s.startsWith('physical-drummer-patches|'));
check(!!list2 && list2.includes(':1:Cat Test'), `save-as landed in Percussion (got: ${list2 || 'none'})`);
check([...files.keys()].some((k) => k.startsWith('patches/user_')), 'second patch file written');

// GM assignment on a keyboard program must be refused (Rock is current
// again only after load; load factory Steel Drum 8 via program param,
// then try to assign): param event type 10, id 0 (program), value 8.
event(10, 0, 0, 8);
pump(4);
sendEditor([0x70, 0, 36]);
const steel = files.get('patches/user_001.pd');
check(steel && steel.readInt32LE(steel.length - 8 - 384 - 64) === 2, 'keyboard-program GM assign did not touch stored patches');

// --- bytes-only export (0x76): posts the patch bytes, writes no media ---
posts.length = 0;
sendEditor([0x76, 8]);
pump(60);
check(posts.some((s) => s.startsWith('physical-drummer-file|Steel Drum|')), 'bytes-only export posts the patch bytes');
check(media.src.get('sd').files.size === 0 && pickDraws === -1, 'bytes-only export touches no media (no picker, no file)');

// --- file export: current Steel Drum factory patch (index 8) to media ---
posts.length = 0;
sendEditor([0x71, 8]);
pump(1400);   /* includes a slow folder pick (parked export resumes on SOURCES) */
const mediaFiles = media.src.get('sd').files;
const steelKey = [...mediaFiles.keys()].find((k) => k.endsWith('Steel Drum.pd'));
check(!!steelKey, 'media export wrote "Steel Drum.pd"');
const exported = steelKey ? mediaFiles.get(steelKey) : null;
check(!!exported && exported.length === 2060 && exported.readUInt32LE(0) === 0x50445044,
  `exported file is a v4 PDPatch (${exported ? exported.length : 0} bytes)`);
check(posts.some((s) => s.startsWith('physical-drummer-file|Steel Drum|') && s.length > 2000),
  'export also posts the patch bytes for Editor download');
check(posts.some((s) => s === 'physical-drummer-export|ok'),
  'media export reports ok (after a pending close)');

// --- file import by drag-drop: drop the exported file back in ---
dropQueue.push('sd/' + steelKey);
e.vibe_wasm_event(12, 3, 1, 0, 0);   // VIBE_EV_MEDIA / DROPPED
pump(160);
const imp1 = files.get('patches/user_003.pd');
check(!!imp1, 'dropped file imported as user_003.pd');
if (imp1) {
  check(imp1.toString('latin1', 24, 72).split('\0')[0] === 'Steel Drum Copy', 'dropped import deduped the factory name');
  check(imp1.readInt32LE(imp1.length - 8 - 384 - 64) === 2, 'dropped import kept Keys category');
}

// --- file import by Editor upload (0x73 begin + 0x74 chunks) ---
posts.length = 0;
sendEditor([0x73, exported.length & 255, (exported.length >> 8) & 255]);
for (let off = 0; off < exported.length; off += 512) {
  sendEditor([0x74, ...exported.subarray(off, Math.min(off + 512, exported.length))]);
}
pump(10);
check(files.has('patches/user_004.pd'), 'uploaded file imported as user_004.pd');
sendEditor([0x60]);
const list3 = posts.find((s) => s.startsWith('physical-drummer-patches|'));
check(!!list3 && list3.includes('Steel Drum Copy 2'), `second import deduped again (got: ${list3 || 'none'})`);

// --- picked folder is not writable: fail fast with the distinct result ---
pickGrantsWritable = false;
pickDelayDraws = 60;
media.src.get('sd').write = false;
posts.length = 0;
{
  const beforeKeys = [...media.src.get('sd').files.keys()].length;
  sendEditor([0x71, 8]);
  pump(300);
  check(posts.some((s) => s === 'physical-drummer-export|failed'), 'non-writable pick reports export failed');
  check(media.src.get('sd').files.size === beforeKeys, 'nothing written for a non-writable pick');
}

console.log(fails ? `\n${fails} FAILURES` : '\nALL PASS');
process.exit(fails ? 1 : 0);
