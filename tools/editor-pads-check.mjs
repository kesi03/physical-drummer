// Headless check of the Editor patch/pads handling: boot the real page
// script with a stub DOM + bridge, then feed it the firmware messages a
// loaded user copy produces and assert the grid follows the copy.
import fs from 'fs';
import vm from 'vm';

const html = fs.readFileSync('firmware/physical-drummer/editor/index.html', 'utf8');
const script = html.match(/<script>([\s\S]*?)<\/script>\s*<\/body>/)[1];

function makeEl(tag) {
  const el = {
    tagName: (tag || 'div').toUpperCase(), children: [], dataset: {}, style: {},
    classList: {
      _s: new Set(),
      add(c) { this._s.add(c); }, remove(c) { this._s.delete(c); },
      toggle(c, f) { if (f === undefined ? !this._s.has(c) : f) this._s.add(c); else this._s.delete(c); },
      contains(c) { return this._s.has(c); }
    },
    _text: '', value: '', disabled: false, maxLength: 0, width: 1100, height: 190,
    set textContent(v) { this._text = v; if (v === '') this.children = []; },
    get textContent() { return this._text; },
    set className(v) { this.classList._s = new Set(String(v).split(/\s+/).filter(Boolean)); },
    get className() { return [...this.classList._s].join(' '); },
    appendChild(c) { this.children.push(c); return c; },
    append(...cs) { for (const c of cs) this.children.push(c); },
    addEventListener(type, fn) { (this._on ??= {})[type] = fn; },
    removeEventListener() {},
    click() { if (this._on && this._on.click) this._on.click(); },
    remove() {},
    setPointerCapture() {}, setAttribute() {},
    querySelectorAll() { return []; },
    querySelector() { return makeEl('div'); },
    getContext() {
      return new Proxy({}, {
        get(t, p) { return p in t ? t[p] : (() => {}); },
        set(t, p, v) { t[p] = v; return true; }
      });
    }
  };
  el.style.setProperty = () => {};
  return el;
}

const bySelector = new Map();
const document = {
  body: makeEl('body'),
  querySelector(sel) {
    if (!bySelector.has(sel)) bySelector.set(sel, makeEl('div'));
    return bySelector.get(sel);
  },
  querySelectorAll() { return []; },
  createElement(tag) { return makeEl(tag); },
  activeElement: null
};
const window = { addEventListener() {}, localStorage: undefined, confirm: () => true };
const sends = [];
const vibe = {
  ready: Promise.resolve(),
  params: [],
  send(bytes) { sends.push(Array.from(bytes)); },
  onValues() {},
  noteOn() {}, noteOff() {}
};

document.documentElement = makeEl('html');
const ctx = vm.createContext({
  document, window, vibe, console, setTimeout, clearTimeout, Promise, Uint8Array, Blob,
  URL: { createObjectURL: () => 'blob:fake', revokeObjectURL: () => {} },
  getComputedStyle: () => ({ getPropertyValue: () => '#ffffff' }),
  TextEncoder, TextDecoder, Number, Math, JSON, Array, Object, String, Boolean, Map, Set, parseInt, parseFloat, isFinite, Number
});
ctx.window = window;
ctx.document = document;

vm.runInContext(script, ctx, { filename: 'editor-index-script.js' });

const enc = new TextEncoder();
const tick = () => new Promise((r) => setTimeout(r, 30));
await tick();

let fails = 0;
const check = (cond, msg) => { console.log((cond ? 'ok: ' : 'FAIL: ') + msg); if (!cond) fails++; };

check(typeof vibe.onData === 'function', 'page registered vibe.onData');
const title0 = bySelector.get('#play-title')?.textContent;
console.log('   title at boot:', JSON.stringify(title0));

// Firmware: user patch 17 "Rock Kit Copy" (base program 0) is loaded.
vibe.onData(enc.encode('physical-drummer-patches|cur=17|dirty=0|users=1:0:0:Rock Kit Copy;2:8:2:Steel Copy;'));
// Its pads: pad 0 = geometry drum 44x40x44 birch, pad 1 = GM 53 ride bell
// (kind 9, freq 1800, modal 5 glockenspiel, p2 .6, pan .5), others factory.
const zero = '0:0.0000:0.0000:0.0000:0.0000:1.0000:0:0:0.0000:0.0000:0.0000:0.0000:0.0000:0.0000:0.0000:0.0000:0:0:0.0000:0.0000:0.0000:0.0000:0.0000::0.0000';
const geom = '16:440.0000:0.5000:0.0000:0.1000:1.2000:0:1:44.0000:40.0000:44.0000:8.0000:0.4000:0.5000:0.6000:0.0000:2:0:42.0000:1.2000:0.5000:0.5000:0.5000:My Tom:0.5000';
const rideBell = '9:1800.0000:5.0000:0.6000:0.5000:1.0000:0:0:0.0000:0.0000:0.0000:0.0000:0.0000:0.0000:0.0000:0.0000:0:0:0.0000:0.0000:0.0000:0.0000:0.0000::0.0000';
const pads = [geom, rideBell, ...Array(14).fill(zero)].join(';');
vibe.onData(enc.encode('physical-drummer-pads|cur=17|pads=' + pads));
await tick();

const title = bySelector.get('#play-title')?.textContent;
console.log('   title after load:', JSON.stringify(title));
check(title === 'Pads · Rock Kit Copy', 'pad grid title follows the loaded copy, not Rock Kit');
check(bySelector.get('#patch-cur')?.textContent === 'PATCH: Rock Kit Copy', 'patch panel shows the copy as current');

// Category dropdowns parsed from the list (id:program:category:name).
const rows = bySelector.get('#user-patches').children;
check(rows.length === 2, 'two user patch rows rendered');
const selOf = (row) => row.children.find((c) => c.tagName === 'SELECT');
check(selOf(rows[0])?.value === '0', 'Rock Kit Copy row category = Drum Kits');
check(selOf(rows[1])?.value === '2', 'Steel Copy row category = Keys');

// Instrument picker: every available instrument, grouped, never filtered.
const flattenOptions = (el) => (el.children || []).flatMap((c) =>
  c.tagName === 'OPTION' ? [c] : flattenOptions(c));
const instOptions = flattenOptions(bySelector.get('#gm-pad'));
const instTexts = instOptions.map((o) => o.textContent);
check(instOptions.length >= 261, `instrument picker lists everything (${instOptions.length} options)`);
check(instTexts.includes('35 Bass drum 2') && instTexts.includes('81 Triangle open'), 'GM drums 35 and 81 present');
check(instTexts.includes('Tumba (low conga)'), 'geometry starting points present');
check(instTexts.includes('Hi-Hat Closed'), 'physical cymbal presets present');
check(instTexts.includes('Geometry drum (physical model)'), 'designer voices present');

const playBox = bySelector.get('#play');
const grid = playBox.children[0];
check(!!grid, 'pad grid built');
const padEls = grid ? grid.children : [];
const pad0 = padEls.find((e) => e.dataset && e.dataset.pad === '0');
const pad1 = padEls.find((e) => e.dataset && e.dataset.pad === '1');
check(!!pad0 && pad0.classList.contains('edited'), 'pad 0 (geometry in the copy) marked edited');
check(!!pad1 && pad1.classList.contains('edited'), 'pad 1 (GM ride bell in the copy) marked edited');
const labelOf = (p) => (p ? p.children[0].textContent : '');
check(labelOf(pad0) === 'My Tom', `pad 0 label shows its custom title (got '${labelOf(pad0)}')`);
check(labelOf(pad1) === 'Ride bell', `pad 1 label shows its GM instrument (got '${labelOf(pad1)}')`);
const pad2 = padEls.find((e) => e.dataset && e.dataset.pad === '2');
check(labelOf(pad2) === 'Hat closed', `pad 2 label stays factory (got '${labelOf(pad2)}')`);

// Pad images: every tile carries an existing image file.
{
  const fs = await import('fs');
  const imgOf = (p) => (p.children.find((c) => c.tagName === 'IMG') || {}).src || '';
  check(imgOf(pad0) === 'images/kit-01-kick.png', `pad 0 image is the kick tile (got '${imgOf(pad0)}')`);
  check(imgOf(pad1) === 'images/gm-53-ride-bell.png', `GM-assigned pad uses the GM image (got '${imgOf(pad1)}')`);
  const padImgs = padEls.map(imgOf);
  check(padImgs.every((src) => src && fs.existsSync('firmware/physical-drummer/editor/' + src)),
    'all 16 pad image files exist in editor/images');
}

// GM tab: pad tiles, 16 per page with a pager.
{
  const gmBox = bySelector.get('#gm');
  check(gmBox.children.length === 16 && gmBox.children[0].dataset.gm === '35', 'GM page 1 shows notes 35-50 as pad tiles');
  const nextBtn = bySelector.get('#gm-next');
  nextBtn._on.click();
  check(gmBox.children.length === 16 && gmBox.children[0].dataset.gm === '51', 'pager Next goes to notes 51-66');
  check(bySelector.get('#gm-page-label').textContent === 'Page 2 / 3', 'pager label shows Page 2 / 3');
  bySelector.get('#gm-prev')._on.click();
  check(gmBox.children[0].dataset.gm === '35', 'pager Prev returns to notes 35-50');
}

// Incoming MIDI flash: pad tile + GM tile light up.
{
  vibe.onData(enc.encode('physical-drummer-midi|1|38|100'));
  const gridNow = bySelector.get('#play').children[0];
  const p1 = gridNow.children.find((e) => e.dataset && e.dataset.pad === '1');
  check(!!p1 && p1.classList.contains('hit'), 'MIDI note-on flashes the matching pad tile');
  const gmNow = bySelector.get('#gm');
  const g38 = gmNow.children.find((e) => e.dataset && e.dataset.gm === '38');
  check(!!g38 && g38.classList.contains('hit'), 'MIDI note-on flashes the GM tile for that note');
}

// A following factory load (cur=0, no designs) must clear the copy's marks.
vibe.onData(enc.encode('physical-drummer-pads|cur=0|pads=' + Array(16).fill(zero).join(';')));
await tick();
const grid2 = bySelector.get('#play').children[0];
const pad0b = (grid2 ? grid2.children : []).find((e) => e.dataset && e.dataset.pad === '0');
check(!!pad0b && !pad0b.classList.contains('edited'), 'factory load clears the copy pad marks');

// --- Physical Designer: setting a pad title, then tweaking a slider ---
{
  const geomNoName = geom.replace(':My Tom:', '::');
  vibe.onData(enc.encode('physical-drummer-pads|cur=0|pads=' + [geomNoName, ...Array(15).fill(zero)].join(';')));
  await tick();
  const gridNow = bySelector.get('#play').children[0];
  const padEl = gridNow.children.find((e) => e.dataset && e.dataset.pad === '0');
  padEl._on.pointerdown({ preventDefault() {}, setPointerCapture() {}, pointerId: 1 });
  bySelector.get('#phys-pad')._on.click();
  await tick();
  const fields1 = bySelector.get('#pd-fields');
  const titleInput = fields1.children[0].children[1];
  check(!!titleInput && titleInput.tagName === 'INPUT', 'physical designer shows a pad title field');
  sends.length = 0;
  titleInput.value = 'My Tom';
  titleInput._on.change();
  const titleSends = sends.filter((s) => s[0] === 0x75 && s[1] === 0);
  check(titleSends.length && String.fromCharCode(...titleSends[titleSends.length - 1].slice(2)) === 'My Tom',
    'setting the title sends it to the firmware (0x75)');
  // tweak the Tension slider (row: title, shape, material, w, h, d, wall, tension)
  const fields2 = bySelector.get('#pd-fields');
  const tensionRange = fields2.children[7].children[1];
  sends.length = 0;
  tensionRange.value = '0.8';
  tensionRange._on.input();
  const afterSends = sends.filter((s) => s[0] === 0x75 && s[1] === 0);
  check(afterSends.length && String.fromCharCode(...afterSends[afterSends.length - 1].slice(2)) === 'My Tom',
    `slider tweak keeps the pad title (got '${afterSends.length ? String.fromCharCode(...afterSends[afterSends.length - 1].slice(2)) : 'no 0x75'}')`);
}

// --- Drum Designer kind change must not clear a title-only pad name ---
{
  const zeroNamed = zero.replace('::0.0000', ':Lead:0.0000');
  const entries = Array(16).fill(zero);
  entries[2] = zeroNamed;
  vibe.onData(enc.encode('physical-drummer-pads|cur=0|pads=' + entries.join(';')));
  await tick();
  const gridNow = bySelector.get('#play').children[0];
  const padEl = gridNow.children.find((e) => e.dataset && e.dataset.pad === '2');
  padEl._on.pointerdown({ preventDefault() {}, setPointerCapture() {}, pointerId: 1 });
  bySelector.get('#edit-pad')._on.click();
  await tick();
  const kindSel = bySelector.get('#dz-kind');
  sends.length = 0;
  kindSel.value = '2';
  kindSel._on.change();
  const nameSends = sends.filter((s) => s[0] === 0x75 && s[1] === 2);
  check(nameSends.length && String.fromCharCode(...nameSends[nameSends.length - 1].slice(2)) === 'Lead',
    `kind change keeps the custom pad title (got '${nameSends.length ? String.fromCharCode(...nameSends[nameSends.length - 1].slice(2)) : 'no 0x75'}')`);
}

// --- JSON export of a user patch via firmware bytes (row EXPORT) ---
vibe.onData(enc.encode('physical-drummer-patches|cur=17|dirty=0|users=1:0:0:Rock Kit Copy;2:8:2:Steel Copy;'));
await tick();
const rows2 = bySelector.get('#user-patches').children;
const exportBtn = rows2[0].children.find((c) => c.textContent === 'EXPORT JSON');
sends.length = 0;
exportBtn.click();
check(sends.some((s) => s[0] === 0x76 && s[1] === 17), 'row EXPORT requests bytes-only patch data (0x76)');
{
  const bin = new Uint8Array(2060);
  const dv = new DataView(bin.buffer);
  dv.setUint32(0, 0x50445044, true);
  dv.setUint32(4, 4, true);
  bin.set(Buffer.from('Rock Kit Copy'), 24);
  dv.setFloat32(76 + 4, 0.4, true);          // decay
  dv.setFloat32(124, 0.9, true);             // master
  bin[132] = 16;                             // pad 0 geometry drum
  dv.setFloat32(524, 44, true);              // geo width
  bin.set(Buffer.from('My Tom'), 1608);      // padNames[0]
  dv.setFloat32(1992, 0.5, true);            // ens[0]
  vibe.onData(enc.encode('physical-drummer-file|Rock Kit Copy|' + Buffer.from(bin).toString('base64')));
  await tick();
  check(bySelector.get('#status').textContent.includes('JSON READY'), `status reports JSON ready (got '${bySelector.get('#status').textContent}')`);
  check(bySelector.get('#dl').classList.contains('open'), 'export opens the copy dialog directly');
  const dlText = bySelector.get('#dl-text').value || '';
  check(dlText.startsWith('{') && dlText.includes('"Rock Kit Copy"'), 'dialog shows the JSON preset content');
  check(dlText.includes('"name": "Snare"'), 'exported JSON names factory pads too (pad 1 = Snare)');
  check(dlText.includes('"name": "My Tom"'), 'exported JSON keeps the custom pad title');
  bySelector.get('#patch-export')._on.click();
  const curText = bySelector.get('#dl-text').value || '';
  check(curText.includes('physical-drummer-preset') && curText.includes('"Rock Kit Copy"'),
    'EXPORT JSON (CURRENT) opens the dialog with the loaded patch');
}

// --- JSON import via the file picker: applies pads/names, then saves as ---
{
  const json = {
    format: 'physical-drummer-preset', formatVersion: 1, name: 'Imported JSON',
    program: 3, category: 1, controls: { decay: 0.42 }, master: 1.1, octave: 0,
    pads: [{ kind: 16, freq: 0, p1: 0, p2: 0, pan: 0, gain: 1, ens: 0.5, name: 'My Tom',
             geo: { shape: 0, material: 0, w: 44, h: 40, d: 44, wall: 8, tension: 0.4, damping: 0.5, strike: 0.6, wires: 0 } }]
  };
  const fileEl = bySelector.get('#patch-file');
  fileEl.files = [{ arrayBuffer: async () => new TextEncoder().encode(JSON.stringify(json)).buffer }];
  sends.length = 0;
  await fileEl._on.change();
  await new Promise((r) => setTimeout(r, 350));
  check(sends.some((s) => s[0] === 0x75 && s[1] === 0 && String.fromCharCode(...s.slice(2)) === 'My Tom'),
    'JSON import sets the pad title via 0x75');
  check(sends.some((s) => s[0] === 0x63 && s[1] === 1 && String.fromCharCode(...s.slice(2)) === 'Imported JSON'),
    'JSON import saves as a new patch in its category (0x63)');
}

console.log(fails ? `\n${fails} FAILURES` : '\nALL PASS');
process.exit(fails ? 1 : 0);
