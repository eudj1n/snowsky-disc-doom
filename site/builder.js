// SPDX-License-Identifier: GPL-2.0-or-later
// The page's package builder: reads the chosen WAD and icon locally, fetches the program and
// the notices from this site (pack/, checked against pack/pack.json), and saves a ZIP. Nothing
// is uploaded. The logic is in discpack.js, which site/test/ checks against `make card`.
import { GAMES, TESTED, COMMON, FREEDOOM_NOTICES, readWad, detectGame, folderName, appFiles, zip } from './discpack.js';

const $ = (id) => document.getElementById(id);
const ICON = 180, ICON_MAX = 256 * 1024;
const state = { wad: null, file: null, iconFile: null, icon: null, nameEdited: false, folderEdited: false, pack: null, common: null };

const mb = (n) => (n / 1048576).toFixed(1) + ' MB';
const hex = (buf) => [...new Uint8Array(buf)].map((b) => b.toString(16).padStart(2, '0')).join('');

function say(text, kind = '') {
  const s = $('status');
  s.textContent = text;
  s.className = 'status ' + kind;
}

function info(lines) {
  const box = $('wad-info');
  box.replaceChildren(...lines.map(([kind, text]) => {
    const p = document.createElement('p');
    p.className = kind;
    p.textContent = text;
    return p;
  }));
  box.hidden = !lines.length;
}

async function loadPack() {
  try {
    const r = await fetch('pack/pack.json', { cache: 'no-cache' });
    if (!r.ok) throw new Error(r.status);
    state.pack = await r.json();
    $('pack-version').textContent = `version ${state.pack.version}`;
  } catch {
    $('pack-version').textContent = 'not found';
    say('This page cannot reach its program files (pack/). Open it from its web address, not as a file.', 'error');
  }
}

// The program and the notices, once, each checked against pack.json's SHA-256.
async function common() {
  if (state.common) return state.common;
  if (!state.pack) throw new Error('The program files are missing from this site.');
  const out = {};
  for (const name of [...COMMON, ...FREEDOOM_NOTICES]) {
    const want = state.pack.files[name];
    if (!want) throw new Error(`pack.json does not list ${name}.`);
    const r = await fetch('pack/' + name, { cache: 'no-cache' });
    if (!r.ok) throw new Error(`Could not fetch ${name} (HTTP ${r.status}).`);
    const data = new Uint8Array(await r.arrayBuffer());
    if (hex(await crypto.subtle.digest('SHA-256', data)) !== want) throw new Error(`${name} does not match its checksum: reload the page and try again.`);
    out[name] = data;
  }
  state.common = out;
  return out;
}

function fillGames(family, chosen) {
  const sel = $('game');
  sel.replaceChildren(...GAMES.filter((g) => g.family === family).map((g) => {
    const o = document.createElement('option');
    o.value = g.id;
    o.textContent = `${g.name} (as ${g.wad})`;
    return o;
  }));
  sel.value = chosen;
}

function game() {
  return GAMES.find((g) => g.id === $('game').value);
}

function syncNames() {
  const g = game();
  if (!g) return;
  if (!state.nameEdited) $('name').value = g.name;
  if (!state.folderEdited) $('folder').value = state.nameEdited ? folderName($('name').value) : g.folder;
}

function enable(on) {
  $('details').disabled = !on;
  $('make').disabled = !on;
  $('game-row').hidden = !on;
}

async function chooseWad(file) {
  state.wad = null;
  state.file = null;
  enable(false);
  say('');
  if (!file) return info([]);
  info([['', `Reading ${file.name}…`]]);
  let bytes, wad;
  try {
    bytes = new Uint8Array(await file.arrayBuffer());
    wad = readWad(bytes);
  } catch (e) {
    return info([['bad', e.message]]);
  }
  const found = detectGame(file.name, wad);
  const lines = [['', `${file.name} · ${mb(bytes.length)} · ${wad.kind}, ${wad.lumps.size} lumps`]];
  if (!found.game) return info([...lines, ...found.notes.map((n) => ['bad', n])]);
  const known = TESTED[hex(await crypto.subtle.digest('SHA-1', bytes))];
  if (known && known.on === 'player') lines.push(['good', `${known.name}: played on a player.`]);
  else if (known) lines.push(['good', `${known.name}: played in the emulator, not yet on a player.`]);
  else lines.push(['warn', 'A version not played yet. It will probably work; if not, please report it.']);
  lines.push(...found.notes.map((n) => ['warn', n]));
  info(lines);
  state.wad = wad;
  state.file = { name: file.name, bytes };
  fillGames(found.game.family, found.game.id);
  state.nameEdited = false;
  syncNames();
  enable(true);
}

// The chosen picture as a 180×180 PNG: cropped to fill the square, or fitted whole on a
// transparent background.
async function renderIcon() {
  if (!state.iconFile) return;
  const fit = document.querySelector('input[name=fit]:checked').value;
  let img;
  try {
    img = await createImageBitmap(state.iconFile);
  } catch {
    img = await new Promise((ok, fail) => {
      const i = new Image();
      i.onload = () => ok(i);
      i.onerror = () => fail(new Error('This picture cannot be read: try a PNG or JPEG.'));
      i.src = URL.createObjectURL(state.iconFile);
    });
  }
  const w = img.width || img.naturalWidth, h = img.height || img.naturalHeight;
  const scale = (fit === 'cover' ? Math.max : Math.min)(ICON / w, ICON / h);
  const c = document.createElement('canvas');
  c.width = c.height = ICON;
  const ctx = c.getContext('2d');
  ctx.imageSmoothingQuality = 'high';
  ctx.drawImage(img, (ICON - w * scale) / 2, (ICON - h * scale) / 2, w * scale, h * scale);
  const blob = await new Promise((ok) => c.toBlob(ok, 'image/png'));
  if (!blob || blob.size > ICON_MAX) throw new Error('The icon came out too big for the player (256 KiB).');
  state.icon = new Uint8Array(await blob.arrayBuffer());
  $('icon-preview').src = URL.createObjectURL(blob);
}

async function chooseIcon(file) {
  state.iconFile = file || null;
  state.icon = null;
  $('icon-fit').hidden = !file;
  if (!file) {
    $('icon-preview').src = 'images/icon.png';
    return;
  }
  try {
    await renderIcon();
    say('');
  } catch (e) {
    state.iconFile = null;
    $('icon-fit').hidden = true;
    $('icon-preview').src = 'images/icon.png';
    say(e.message, 'error');
  }
}

// Raw DEFLATE through the browser's CompressionStream, where it has one; else stored.
function deflater() {
  try {
    new CompressionStream('deflate-raw');
  } catch {
    return undefined;
  }
  return async (bytes) => new Uint8Array(await new Response(new Blob([bytes]).stream().pipeThrough(new CompressionStream('deflate-raw'))).arrayBuffer());
}

async function build(ev) {
  ev.preventDefault();
  const g = game(), name = $('name').value.trim(), folder = $('folder').value.trim();
  if (!state.file || !g) return say('Choose a WAD first.', 'error');
  if (!name) return say('Give the app a name.', 'error');
  if (!/^[a-z0-9._-]+$/.test(folder) || /^[.-]/.test(folder)) return say('The folder name may have only a–z, 0–9, dot, dash and underscore.', 'error');
  $('build').disabled = true;
  try {
    say('Fetching the program…');
    const files = appFiles({
      game: g, name, iwad: state.file.bytes, common: await common(), icon: state.icon,
      freedoom: g.id.startsWith('freedoom') || state.wad.lumps.has('FREEDOOM'),
    });
    say('Packing…');
    const blob = new Blob(await zip([{ folder, files }], deflater()), { type: 'application/zip' });
    const a = document.createElement('a');
    a.href = URL.createObjectURL(blob);
    a.download = `${folder}.zip`;
    document.body.append(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(a.href), 60000);
    say(`Saved ${folder}.zip (${mb(blob.size)}). Unzip it and copy the “${folder}” folder into Apps on the card.`, 'done');
  } catch (e) {
    say(e.message, 'error');
  } finally {
    $('build').disabled = false;
  }
}

$('wad').addEventListener('change', (e) => chooseWad(e.target.files[0]));
$('game').addEventListener('change', syncNames);
$('name').addEventListener('input', () => { state.nameEdited = true; syncNames(); });
$('folder').addEventListener('input', () => { state.folderEdited = true; });
$('icon').addEventListener('change', (e) => chooseIcon(e.target.files[0]));
for (const r of document.querySelectorAll('input[name=fit]')) r.addEventListener('change', () => renderIcon().catch((e) => say(e.message, 'error')));
$('icon-reset').addEventListener('click', () => { $('icon').value = ''; chooseIcon(null); });
$('builder-form').addEventListener('submit', build);
loadPack();
