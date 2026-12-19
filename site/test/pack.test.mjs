// SPDX-License-Identifier: GPL-2.0-or-later
// The builder's logic against `make card`: run `make card` first, then
//   node --test site/test/
// The games whose WADs are in wad/ are compared file by file with dist/card/apps/; the rest of
// the checks need no WAD.
import { test } from 'node:test';
import assert from 'node:assert/strict';
import { createHash } from 'node:crypto';
import { execFileSync } from 'node:child_process';
import { deflateRawSync } from 'node:zlib';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import {
  GAMES, TESTED, COMMON, FREEDOOM_NOTICES, readWad, detectGame, folderName, manifest, args, appFiles, zip,
} from '../discpack.js';

const ROOT = path.resolve(import.meta.dirname, '../..');
const CARD = path.join(ROOT, 'dist/card/apps');
const read = (p) => new Uint8Array(fs.readFileSync(p));
const sha1 = (b) => createHash('sha1').update(b).digest('hex');
const built = GAMES.filter((g) => fs.existsSync(path.join(CARD, g.folder, g.wad)));

// A WAD of the given kind with the given lump names, all empty.
function wad(kind, names) {
  const b = new Uint8Array(12 + 16 * names.length), v = new DataView(b.buffer);
  b.set(new TextEncoder().encode(kind));
  v.setInt32(4, names.length, true);
  v.setInt32(8, 12, true);
  names.forEach((n, i) => { b.set(new TextEncoder().encode(n), 12 + 16 * i + 8); v.setInt32(12 + 16 * i, 12, true); });
  return b;
}

function common(folder) {
  const c = {};
  for (const n of [...COMMON, ...FREEDOOM_NOTICES]) {
    const p = path.join(CARD, folder, n);
    if (fs.existsSync(p)) c[n] = read(p);
  }
  return c;
}

test('the game table is app/', () => {
  for (const g of GAMES) {
    const dir = path.join(ROOT, 'app', g.folder);
    assert.equal(fs.readFileSync(path.join(dir, 'app.json'), 'utf8'), manifest(g.name), g.folder);
    assert.equal(fs.readFileSync(path.join(dir, 'doom.args'), 'utf8'), args(g), g.folder);
  }
  const folders = fs.readdirSync(path.join(ROOT, 'app')).filter((d) => fs.existsSync(path.join(ROOT, 'app', d, 'doom.args')));
  assert.deepEqual(folders.sort(), GAMES.map((g) => g.folder).sort());
});

test('make card has built at least Freedoom', () => {
  assert.ok(built.some((g) => g.id === 'freedoom1'), 'run scripts/fetch-freedoom.sh and make card');
});

for (const g of built) {
  test(`${g.folder}: the builder's files are make card's`, () => {
    const dir = path.join(CARD, g.folder);
    const iwad = read(path.join(dir, g.wad));
    const found = detectGame(g.wad, readWad(iwad));
    assert.equal(found.game?.id, g.id);
    assert.deepEqual(found.notes, []);
    if (g.id.startsWith('freedoom')) assert.ok(TESTED[sha1(iwad)], `${g.wad} is Freedoom 0.13.0`);
    const files = appFiles({ game: g, name: g.name, iwad, common: common(g.folder) });
    assert.deepEqual(files.map((f) => f.name).sort(), fs.readdirSync(dir).sort());
    for (const f of files) assert.ok(Buffer.from(f.data).equals(fs.readFileSync(path.join(dir, f.name))), f.name);
  });
}

test('the archive unpacks to the same folders, modes included', async () => {
  const games = built.filter((g) => g.id.startsWith('freedoom'));
  for (const deflate of [undefined, async (b) => new Uint8Array(deflateRawSync(b, { level: 9 }))]) {
    const tmp = fs.mkdtempSync(path.join(os.tmpdir(), 'discpack-'));
    try {
      const folders = games.map((g) => ({
        folder: g.folder,
        files: appFiles({ game: g, name: g.name, iwad: read(path.join(CARD, g.folder, g.wad)), common: common(g.folder) }),
      }));
      fs.writeFileSync(path.join(tmp, 'p.zip'), Buffer.concat(await zip(folders, deflate)));
      execFileSync('unzip', ['-q', path.join(tmp, 'p.zip'), '-d', path.join(tmp, 'out')]);
      for (const g of games) {
        const dir = path.join(CARD, g.folder), out = path.join(tmp, 'out', g.folder);
        assert.deepEqual(fs.readdirSync(out).sort(), fs.readdirSync(dir).sort());
        for (const n of fs.readdirSync(dir)) {
          assert.ok(fs.readFileSync(path.join(out, n)).equals(fs.readFileSync(path.join(dir, n))), n);
          assert.equal(fs.statSync(path.join(out, n)).mode & 0o111, n === 'doom' ? 0o111 : 0, n);
        }
      }
    } finally {
      fs.rmSync(tmp, { recursive: true, force: true });
    }
  }
});

test('a chosen icon replaces ours, nothing else', () => {
  const g = GAMES.find((x) => x.id === 'freedoom1'), icon = new Uint8Array([1, 2, 3]);
  const c = Object.fromEntries([...COMMON, ...FREEDOOM_NOTICES].map((n) => [n, new Uint8Array([0])]));
  const files = appFiles({ game: g, name: 'My Doom', iwad: new Uint8Array([9]), common: c, icon });
  assert.deepEqual(files.find((f) => f.name === 'icon.png').data, icon);
  assert.match(new TextDecoder().decode(files.find((f) => f.name === 'app.json').data), /"name": "My Doom"/);
});

test('detection: by name, by contents, and refusals', () => {
  const d1 = readWad(wad('IWAD', ['E1M1', 'E2M1'])), d2 = readWad(wad('IWAD', ['MAP01']));
  const id = (name, w) => detectGame(name, w).game?.id;
  assert.equal(id('DOOM.WAD', d1), 'doom');
  assert.equal(id('C:\\\\games\\\\doom2.wad', d2), 'doom2');
  assert.equal(id('tnt.wad', d2), 'tnt');
  assert.equal(id('plutonia.wad', d2), 'plutonia');
  assert.equal(id('doom1.wad', readWad(wad('IWAD', ['E1M1']))), 'doom1');
  assert.equal(id('game.wad', d1), 'doom');
  assert.equal(id('game.wad', readWad(wad('IWAD', ['E1M1']))), 'doom1');
  assert.equal(id('game.wad', d2), 'doom2');
  assert.equal(id('doom.wad', d2), 'doom2'); // the maps win over a wrong name
  assert.equal(id('x.wad', readWad(wad('IWAD', ['FREEDOOM', 'MAP01']))), 'freedoom2');
  assert.equal(id('x.wad', readWad(wad('IWAD', ['FREEDOOM', 'E1M1']))), 'freedoom1');
  assert.equal(detectGame('game.wad', d2).notes.length, 1);
  assert.equal(id('mod.wad', readWad(wad('PWAD', ['MAP01']))), undefined);
  assert.equal(id('x.wad', readWad(wad('IWAD', ['HERETIC']))), undefined);
  assert.throws(() => readWad(new TextEncoder().encode('PK\\x03\\x04 not a wad')));
  const broken = wad('IWAD', ['E1M1']); new DataView(broken.buffer).setInt32(8, 1 << 30, true);
  assert.throws(() => readWad(broken));
});

test('folder names', () => {
  assert.equal(folderName('Doom II'), 'doom-ii');
  assert.equal(folderName('TNT: Evilution'), 'tnt-evilution');
  assert.equal(folderName('Мой Doom'), 'doom');
  assert.equal(folderName('...'), 'doom-game');
  assert.equal(folderName('a'.repeat(80)).length, 48);
});
