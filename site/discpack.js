// SPDX-License-Identifier: GPL-2.0-or-later
// snowsky-disc-doom's package builder: the logic, with no browser or Node specifics, so that
// site/test/pack.test.mjs checks it against `make card` and scripts/site.mjs uses it for the
// release's Freedoom archive. In the page everything runs on the user's own machine: no file
// is uploaded anywhere.

// The games, as app/<folder>/ has them (the test checks this table against app/).
export const GAMES = [
  { id: 'freedoom1', wad: 'freedoom1.wad', folder: 'freedoom', name: 'Freedoom', family: 'doom1' },
  { id: 'freedoom2', wad: 'freedoom2.wad', folder: 'freedoom2', name: 'Freedoom 2', family: 'doom2' },
  { id: 'doom1', wad: 'doom1.wad', folder: 'doom1', name: 'Doom (shareware)', family: 'doom1' },
  { id: 'doom', wad: 'doom.wad', folder: 'doom', name: 'Doom', family: 'doom1' },
  { id: 'doom2', wad: 'doom2.wad', folder: 'doom2', name: 'Doom II', family: 'doom2' },
  { id: 'plutonia', wad: 'plutonia.wad', folder: 'plutonia', name: 'Plutonia', family: 'doom2' },
  { id: 'tnt', wad: 'tnt.wad', folder: 'tnt', name: 'TNT: Evilution', family: 'doom2' },
];

// Versions that have been played, by SHA-1 of the whole file, and where: 'player' (a real
// SNOWSKY DISC) or 'emulator' (snowsky-disc-qemu's stock V2.73 guest). docs/plan.md has the runs.
export const TESTED = {
  '9b07b02ab3c275a6a7570c3f73cc20d63a0e3833': { name: 'The Ultimate Doom 1.9', on: 'player' },
  '7ec7652fcfce8ddc6e801839291f0e28ef1d5ae7': { name: 'Doom II 1.9', on: 'player' },
  '97bb88094a51457a8dcad98c58be22a2d0fa9a37': { name: 'Freedoom: Phase 1 0.13.0', on: 'player' },
  '975f781e6d801c0a23e3caa33f70493efe68a880': { name: 'Freedoom: Phase 2 0.13.0', on: 'emulator' },
};

export const FREEDOOM_NOTICES = ['FREEDOOM-COPYING.txt', 'FREEDOOM-CREDITS.txt', 'FREEDOOM-CREDITS-MUSIC.txt'];
export const COMMON = ['doom', 'icon.png', 'README.txt', 'COPYING.txt', 'MUSL-COPYRIGHT.txt'];

const ascii = (bytes, at, n) => {
  let s = '';
  for (let i = 0; i < n && bytes[at + i]; i++) s += String.fromCharCode(bytes[at + i]);
  return s;
};

// A WAD's kind ('IWAD' or 'PWAD') and its lump names (upper case).
export function readWad(bytes) {
  if (bytes.length < 12) throw new Error('This file is too short to be a WAD.');
  const kind = ascii(bytes, 0, 4);
  if (kind !== 'IWAD' && kind !== 'PWAD') throw new Error('This is not a WAD file (no IWAD or PWAD header).');
  const view = new DataView(bytes.buffer, bytes.byteOffset, bytes.byteLength);
  const count = view.getInt32(4, true), table = view.getInt32(8, true);
  if (count < 0 || table < 12 || table + count * 16 > bytes.length) throw new Error('This WAD is damaged: its lump table lies outside the file.');
  const lumps = new Set();
  for (let i = 0; i < count; i++) lumps.add(ascii(bytes, table + i * 16 + 8, 8).toUpperCase());
  return { kind, lumps };
}

// Which game an IWAD is. The engine knows a game by its file name (doom.wad, doom2.wad, ...),
// so that name decides first; the lumps confirm it, or decide when the name is unknown.
export function detectGame(fileName, wad) {
  const base = fileName.split(/[\\/]/).pop().toLowerCase();
  const family = wad.lumps.has('MAP01') ? 'doom2' : wad.lumps.has('E1M1') ? 'doom1' : null;
  const notes = [];
  if (wad.kind !== 'IWAD') return { game: null, notes: ['This is a mod (PWAD), not a game: the builder takes a game\'s IWAD.'] };
  if (!family) return { game: null, notes: ['This IWAD has neither E1M1 nor MAP01: it is not a Doom game this engine plays.'] };
  let game = GAMES.find((g) => g.wad === base);
  if (game && game.family !== family) {
    notes.push(`The file is named ${base}, but its maps are those of ${family === 'doom2' ? 'Doom II' : 'Doom'}.`);
    game = null;
  }
  if (!game) {
    if (wad.lumps.has('FREEDOOM')) game = GAMES.find((g) => g.id === (family === 'doom2' ? 'freedoom2' : 'freedoom1'));
    else if (family === 'doom2') game = GAMES.find((g) => g.id === 'doom2');
    else game = GAMES.find((g) => g.id === (wad.lumps.has('E2M1') ? 'doom' : 'doom1'));
    notes.push(`Taken for ${game.name} by its contents; choose another game below if that is wrong.`);
  }
  return { game, notes };
}

// The folder's name on the card: what the player accepts for a path, kept short.
export function folderName(text) {
  const s = text.toLowerCase().replace(/[^a-z0-9._-]+/g, '-').replace(/^[-.]+|[-.]+$/g, '').slice(0, 48);
  return s || 'doom-game';
}

export function manifest(name) {
  const m = {
    schema_version: 1, name, executable: 'doom', icon: 'icon.png',
    audio_mode: 'self', power_manage: 'y', long_press_exit: 'y',
  };
  return JSON.stringify(m, null, 2) + '\n';
}

export function args(game) {
  return `-iwad ${game.wad} -mb 16\n`;
}

// The files of one app folder, as `make card` writes them. `common` maps each COMMON (and,
// for Freedoom, FREEDOOM_NOTICES) name to its bytes; `icon`, when given, replaces ours.
// `freedoom` adds Freedoom's notices: a Freedoom game, or Freedoom's WAD under another game's
// name (its licence goes wherever it goes).
export function appFiles({ game, name, iwad, common, icon, freedoom = game.id.startsWith('freedoom') }) {
  const text = (s) => new TextEncoder().encode(s);
  const files = [
    { name: 'app.json', data: text(manifest(name)) },
    { name: 'doom.args', data: text(args(game)) },
    { name: game.wad, data: iwad },
  ];
  for (const n of COMMON) {
    if (n === 'icon.png' && icon) files.push({ name: n, data: icon });
    else files.push({ name: n, data: common[n], mode: n === 'doom' ? 0o755 : 0o644 });
  }
  if (freedoom) for (const n of FREEDOOM_NOTICES) files.push({ name: n, data: common[n] });
  return files;
}

// ---- ZIP ----

const CRC_TABLE = (() => {
  const t = new Uint32Array(256);
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    t[n] = c >>> 0;
  }
  return t;
})();

export function crc32(bytes) {
  let c = 0xffffffff;
  for (let i = 0; i < bytes.length; i++) c = CRC_TABLE[(c ^ bytes[i]) & 0xff] ^ (c >>> 8);
  return (c ^ 0xffffffff) >>> 0;
}

// The parts of a ZIP file, for a Blob or to join. `folders` is a list of { folder, files }:
// each folder becomes a top-level directory. `deflate`, when given, is an async function from
// bytes to raw DEFLATE bytes; a file is stored when that does not make it smaller. A fixed date
// keeps the same inputs giving the same bytes. No ZIP64: every size stays under 4 GiB.
export async function zip(folders, deflate) {
  const enc = new TextEncoder();
  const time = 0, date = ((2026 - 1980) << 9) | (1 << 5) | 1; // 2026-01-01 00:00
  const parts = [], central = [];
  let offset = 0;
  const entries = folders.flatMap(({ folder, files }) => [
    { name: folder + '/', data: new Uint8Array(0), dir: true },
    ...files.map((f) => ({ ...f, name: `${folder}/${f.name}` })),
  ]);
  for (const e of entries) {
    const name = enc.encode(e.name), crc = crc32(e.data), size = e.data.length;
    let body = e.data, method = 0;
    if (deflate && size) {
      const packed = await deflate(e.data);
      if (packed.length < size) { body = packed; method = 8; }
    }
    const local = new DataView(new ArrayBuffer(30));
    local.setUint32(0, 0x04034b50, true);
    local.setUint16(4, 20, true); // version needed: 2.0
    local.setUint16(6, 0x0800, true); // UTF-8 names
    local.setUint16(8, method, true);
    local.setUint16(10, time, true);
    local.setUint16(12, date, true);
    local.setUint32(14, crc, true);
    local.setUint32(18, body.length, true);
    local.setUint32(22, size, true);
    local.setUint16(26, name.length, true);
    parts.push(new Uint8Array(local.buffer), name, body);
    const mode = e.dir ? 0o40755 : 0o100000 | (e.mode ?? 0o644);
    const c = new DataView(new ArrayBuffer(46));
    c.setUint32(0, 0x02014b50, true);
    c.setUint16(4, (3 << 8) | 20, true); // made by: Unix, 2.0 (so unzip keeps the modes)
    c.setUint16(6, 20, true);
    c.setUint16(8, 0x0800, true);
    c.setUint16(10, method, true);
    c.setUint16(12, time, true);
    c.setUint16(14, date, true);
    c.setUint32(16, crc, true);
    c.setUint32(20, body.length, true);
    c.setUint32(24, size, true);
    c.setUint16(28, name.length, true);
    c.setUint32(38, ((mode << 16) | (e.dir ? 0x10 : 0)) >>> 0, true);
    c.setUint32(42, offset, true);
    central.push(new Uint8Array(c.buffer), name);
    offset += 30 + name.length + body.length;
  }
  const centralSize = central.reduce((n, p) => n + p.length, 0);
  const end = new DataView(new ArrayBuffer(22));
  end.setUint32(0, 0x06054b50, true);
  end.setUint16(8, entries.length, true);
  end.setUint16(10, entries.length, true);
  end.setUint32(12, centralSize, true);
  end.setUint32(16, offset, true);
  return [...parts, ...central, new Uint8Array(end.buffer)];
}
