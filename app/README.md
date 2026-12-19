# The app folders

`make card` copies each game's folder here to `dist/card/apps/<folder>/`, with the program, our
icon, the WAD and the notices (README.txt, the GPL, musl's and Freedoom's licences). On the
player a folder is `/tmp/sdcard/apps/<folder>/`; Browse files → its `app.json` → Install puts it
on the home screen.

**The games.** One app per game, so each has its own entry, saves and log. All run the same
`doom` with the same `icon.png` (ours: `tools/icon/make_icon.py`); only `app.json`'s name and
`doom.args`'s `-iwad` differ. `make card` adds a game's folder only when its WAD is in `wad/`:

| Folder | Name | WAD |
|---|---|---|
| `freedoom` | Freedoom | `freedoom1.wad` (`scripts/fetch-freedoom.sh`), with its licence and credits |
| `freedoom2` | Freedoom 2 | `freedoom2.wad` (the same) |
| `doom1` | Doom (shareware) | `doom1.wad` |
| `doom` | Doom | `doom.wad` (Doom, or The Ultimate Doom) |
| `doom2` | Doom II | `doom2.wad` |
| `plutonia` | Plutonia | `plutonia.wad` |
| `tnt` | TNT: Evilution | `tnt.wad` |

WAD names in `wad/` are lower case. Commercial WADs are the user's own: never committed or
shipped.

- `app.json`: FiiO's manifest (schema 1). The icon is PNG, at most 180×180 and 256 KiB, our
  own artwork (no id Software or Bethesda logos).
- `doom.args`: the engine's arguments. The supervisor starts the app with none, in its folder;
  `main()` puts these words first. `-file <pwad>` adds a mod, `-sfxgain`, `-musicgain` and
  `-dacatt` set the loudness ([sound](../docs/audio.md)).
- The engine writes `.savegame/` and `doom.log` in the folder.

`fbtest`, `tonetest` and `tonetest-self` are the check apps: `make card-checks` adds them to
`dist/card/`. They are not released.
