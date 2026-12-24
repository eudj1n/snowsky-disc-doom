# Releases and the page

The public side of the project: the release files, the page at
<https://eudj1n.github.io/snowsky-disc-doom/> and its package builder. Publishing anything (a
push, a tag, a release, a Pages setting) is the owner's decision, each time.

## What is distributed

| File | Holds | Where |
|---|---|---|
| `snowsky-disc-doom-freedoom.zip` | `freedoom/` and `freedoom2/`, ready for the card: the program, `app.json`, `doom.args`, our icon, the WAD, the notices | each release |
| `snowsky-disc-doom-program.zip` | `snowsky-disc-doom/`: the program and its notices (README.txt, the GPL, musl's licence), our icon | each release; the page's builder serves these files |
| `SHA256SUMS` | the two archives' SHA-256 | each release |
| the page | `site/` with the screenshots and our icon; `pack/` from the release's program archive and Freedoom's notices, with `pack.json` (version, SHA-256 of each file) | GitHub Pages |

Every game folder carries `README.txt` (version, install, controls, the source link of this exact
commit), `COPYING.txt` (GPL-2.0) and `MUSL-COPYRIGHT.txt` (musl 1.2.2, linked in statically). The
Freedoom folders add Freedoom's licence and credits (BSD-3-Clause: the notice must go with the
WADs). The corresponding source is the tagged commit: doomgeneric and Chocolate Doom's files are
in the repository, and the toolchain is pinned by SHA-256.

**Commercial WADs are never distributed**: not in the repository, a release or the page. The
builder packs the user's own WAD in their browser.

## The builder

`site/discpack.js` holds the logic (WAD reading, game detection, the folder's files, ZIP), with
no browser specifics; `site/builder.js` is the page's glue. Nothing is uploaded: the page's CSP
allows connections to its own site only, and it fetches nothing but `pack/`.

- **Games:** the engine knows a game by the IWAD's file name, so the package stores it under the
  game's canonical name (`doom2.wad`, …). The page proposes the game from the file name, checked
  against the maps (`E1M1` or `MAP01`); a Freedoom WAD (lump `FREEDOOM`) gets Freedoom's notices
  whatever the game chosen. A PWAD, a WAD without either map, or a damaged directory is refused.
- **Known versions:** `TESTED` in `discpack.js` lists, by SHA-1, the WADs that have been played
  and where (`player` or `emulator`). Add one only with a run recorded in [plan](plan.md).
- **Icon:** any picture the browser can read, drawn into 180×180 (cropped to fill, or fitted
  whole on transparency) and saved as PNG; the player's limit is 256 KiB.
- **ZIP:** a top-level folder named by the user (`a–z 0–9 . _ -`), UTF-8 names, Unix modes (the
  program is executable), DEFLATE through the browser's `CompressionStream` where it has one.

`site/test/pack.test.mjs` checks the builder against `make card`: every game folder whose WAD is
in `wad/` must come out byte for byte, through the ZIP too, modes included.

## Checks

```sh
scripts/fetch-freedoom.sh && scripts/toolchain.sh make && make card
node --test site/test/pack.test.mjs
ALLOW_DIRTY=1 node scripts/site.mjs release dist/release     # uncommitted work: a preview only
node scripts/site.mjs site dist/release dist/site
python3 -m http.server -b 127.0.0.1 -d dist/site 8000        # http://127.0.0.1:8000/
```

The CI workflow runs the same on every push to `main` and every pull request.

## Making a release

1. The tag: `v<major>.<minor>.<patch>` on `main`, pushed. `release.yml` builds everything from
   the pinned toolchain, requires the package's version to be the tag, and leaves a **draft**
   release with the three files.
2. The owner reads the draft and publishes it. `pages.yml` then deploys the page, whose builder
   serves that release's program.
   - **A pre-release** (to try a build on the player first) leaves the page alone, and
     `releases/latest` still means the last full release. Making it a release later deploys
     the page from its tag.
3. A change to the page alone (`site/`, the screenshots, the icon) redeploys on its push to
   `main`, with the latest release's program. Nothing deploys before the first release.
   - Text that describes an unreleased program goes live with that push. To put the released
     page back: `gh workflow run pages.yml --ref <tag> -f tag=<tag>` (its files and program).

**Once, in the repository's settings** (the owner): Pages → Source: *GitHub Actions*; then
Environments → `github-pages` → deployment branches and tags: add the tag rule `v*` beside
`main`, or a release's deployment is refused.

## Releases

| Tag | Date | What |
|---|---|---|
| `v0.1.0` | 2026-12-19 | The first: Doom, Doom II, Final Doom and Freedoom (Phase 1 and 2) as apps, effects and OPL music, keys and touch, the page and its builder |
| `v0.1.1` | 2026-12-24 | A pre-release on 2026-12-23, made the release once it worked on the owner's player. The [review's](technical-review.md) fixes: long effects end, a failed save keeps the old slot, the log never reaches internal flash. The input core: menu sliders both ways (Vol± held), saves named after the level, held actions released on a change of context ([plan](v0.2.0.md#order)) |

## Checked

2026-12-19, before the first release (local, uncommitted work):
- The builder in Chrome: Freedoom 2 renamed "Freedoom 2 Test" with a wide picture fitted as the
  icon, and Doom II from `DOOM2.WAD`; both archives unpacked to `make card`'s folders except the
  expected `app.json` name and `icon.png` (180×180 RGBA PNG). A PWAD and a non-WAD were refused.
  No horizontal overflow at 390 px.
- In a stock V2.73 guest (emulator `18a3473`): the builder's Freedoom 2 folder installed from
  Browse files ("App installed"), its own icon and name on the home screen, launched, played
  MAP01. Under qemu-user, Freedoom 2 with music: title music, peak −6.6 dBFS.
