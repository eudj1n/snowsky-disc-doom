#!/usr/bin/env node
// SPDX-License-Identifier: GPL-2.0-or-later
// The release's files and the web page, from the same pieces:
//   node scripts/site.mjs release <dir>       from `make card`: <dir>/ gets
//       snowsky-disc-doom-freedoom.zip   the Freedoom apps (freedoom, freedoom2), ready for the card
//       snowsky-disc-doom-program.zip    the program and its notices, as each game folder has them
//       SHA256SUMS
//   node scripts/site.mjs site <dir> <out>    the page in <out>/, its builder's files (pack/) taken
//       from the release in <dir>, after checking SHA256SUMS
// The page then serves the very program the release holds. A preview of uncommitted work:
//   make card && ALLOW_DIRTY=1 node scripts/site.mjs release dist/release
//   node scripts/site.mjs site dist/release dist/site && python3 -m http.server -d dist/site 8000
import { createHash } from 'node:crypto';
import { deflateRawSync, inflateRawSync } from 'node:zlib';
import fs from 'node:fs';
import path from 'node:path';
import { COMMON, FREEDOOM_NOTICES, zip } from '../site/discpack.js';

const ROOT = path.resolve(import.meta.dirname, '..');
const CARD = path.join(ROOT, 'dist/card/apps');
const FREEDOOM_ZIP = 'snowsky-disc-doom-freedoom.zip';
const PROGRAM_ZIP = 'snowsky-disc-doom-program.zip';
const PROGRAM_FOLDER = 'snowsky-disc-doom';
const SITE_FILES = ['index.html', 'style.css', 'builder.js', 'discpack.js'];
const IMAGES = ['docs/images/doom-e1m1.png', 'docs/images/doom-menu.png', 'app/icon.png'];

const sha256 = (b) => createHash('sha256').update(b).digest('hex');
const deflate = async (b) => new Uint8Array(deflateRawSync(b, { level: 9 }));
const die = (msg) => { console.error(msg); process.exit(1); };

function folder(dir, only) {
  const names = only ?? fs.readdirSync(dir).sort();
  return names.map((name) => {
    const p = path.join(dir, name);
    if (!fs.existsSync(p)) die(`${p} is missing: run make card (and scripts/fetch-freedoom.sh) first`);
    return { name, data: new Uint8Array(fs.readFileSync(p)), mode: fs.statSync(p).mode & 0o111 ? 0o755 : 0o644 };
  });
}

async function release(out) {
  fs.mkdirSync(out, { recursive: true });
  const freedoom = ['freedoom', 'freedoom2'].map((f) => ({ folder: f, files: folder(path.join(CARD, f)) }));
  const doom = freedoom[0].files.find((f) => f.name === 'doom');
  const built = path.join(ROOT, 'build/mips/doom');
  if (!fs.existsSync(built) || sha256(fs.readFileSync(built)) !== sha256(doom.data)) die('dist/card is older than build/mips/doom: run make card again');
  const readme = new TextDecoder().decode(freedoom[0].files.find((f) => f.name === 'README.txt').data);
  if (/-dirty|unknown/.test(readme.split('\n')[0]) && !process.env.ALLOW_DIRTY) die(`not a clean build (ALLOW_DIRTY=1 for a preview): ${readme.split('\n')[0]}`);
  const program = [{ folder: PROGRAM_FOLDER, files: folder(path.join(CARD, 'freedoom'), COMMON) }];
  const sums = [];
  for (const [name, folders] of [[FREEDOOM_ZIP, freedoom], [PROGRAM_ZIP, program]]) {
    const data = Buffer.concat(await zip(folders, deflate));
    fs.writeFileSync(path.join(out, name), data);
    sums.push(`${sha256(data)}  ${name}`);
  }
  fs.writeFileSync(path.join(out, 'SHA256SUMS'), sums.join('\n') + '\n');
  console.log(sums.join('\n'));
}

// The entries of a ZIP that zip() wrote: { name: bytes }.
function unzip(data) {
  const v = new DataView(data.buffer, data.byteOffset, data.byteLength);
  const end = data.length - 22;
  if (v.getUint32(end, true) !== 0x06054b50) die('not a ZIP written by discpack (no plain end record)');
  const out = {};
  let p = v.getUint32(end + 16, true);
  for (let i = 0; i < v.getUint16(end + 10, true); i++, p += 46 + v.getUint16(p + 28, true)) {
    const method = v.getUint16(p + 10, true), size = v.getUint32(p + 20, true), at = v.getUint32(p + 42, true);
    const name = new TextDecoder().decode(data.subarray(p + 46, p + 46 + v.getUint16(p + 28, true)));
    if (name.endsWith('/')) continue;
    const body = data.subarray(at + 30 + v.getUint16(at + 26, true), at + 30 + v.getUint16(at + 26, true) + size);
    out[name] = method === 8 ? new Uint8Array(inflateRawSync(body)) : body;
  }
  return out;
}

function site(dir, out) {
  const sums = fs.readFileSync(path.join(dir, 'SHA256SUMS'), 'utf8').trim().split('\n').map((l) => l.split(/\s+/));
  for (const [sum, name] of sums) if (sha256(fs.readFileSync(path.join(dir, name))) !== sum) die(`${name} does not match SHA256SUMS`);
  fs.rmSync(out, { recursive: true, force: true });
  fs.mkdirSync(path.join(out, 'images'), { recursive: true });
  fs.mkdirSync(path.join(out, 'pack'));
  for (const f of SITE_FILES) fs.copyFileSync(path.join(ROOT, 'site', f), path.join(out, f));
  for (const f of IMAGES) fs.copyFileSync(path.join(ROOT, f), path.join(out, 'images', path.basename(f)));
  const program = unzip(new Uint8Array(fs.readFileSync(path.join(dir, PROGRAM_ZIP))));
  const freedoom = unzip(new Uint8Array(fs.readFileSync(path.join(dir, FREEDOOM_ZIP))));
  const files = {};
  for (const [names, from, prefix] of [[COMMON, program, PROGRAM_FOLDER], [FREEDOOM_NOTICES, freedoom, 'freedoom']]) {
    for (const n of names) {
      const data = from[`${prefix}/${n}`];
      if (!data) die(`${prefix}/${n} is not in the release`);
      fs.writeFileSync(path.join(out, 'pack', n), data);
      files[n] = sha256(data);
    }
  }
  const head = new TextDecoder().decode(program[`${PROGRAM_FOLDER}/README.txt`]).split('\n')[0];
  const version = head.replace(/^snowsky-disc-doom\s+/, '');
  fs.writeFileSync(path.join(out, 'pack', 'pack.json'), JSON.stringify({ version, files }, null, 2) + '\n');
  fs.writeFileSync(path.join(out, '.nojekyll'), '');
  console.log(`${out}: version ${version}, ${Object.keys(files).length} pack files`);
}

const [cmd, a, b] = process.argv.slice(2);
if (cmd === 'release' && a) await release(a);
else if (cmd === 'site' && a && b) site(a, b);
else die('usage: node scripts/site.mjs release <dir> | site <dir> <out>');
