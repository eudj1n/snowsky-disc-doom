# The app folder

`make card` copies this folder to `dist/card/apps/doom/`, adds the built `doom` and every
`wad/*.wad`, and drops this README. On the player it is `/tmp/sdcard/apps/doom/`.

- `app.json`: FiiO's manifest (schema 1). No `icon` yet: an icon must be our own artwork,
  PNG, at most 180×180 and 256 KiB (no id Software or Bethesda logos).
- `doom.args`: the engine's arguments. The supervisor starts the app with none, in this
  folder, so `main()` passes `@doom.args` (doomgeneric expands response files).
- The WAD: `freedoom1.wad` (scripts/fetch-freedoom.sh), or your own `doom1.wad`,
  `doom.wad` or `doom2.wad` with `-iwad` changed. Commercial WADs are never committed or
  shipped.
- Saves and `default.cfg` are written here by the engine (its config folder is `.`).
