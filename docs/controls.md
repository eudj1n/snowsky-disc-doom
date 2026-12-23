# Controls

What the app does now (`v0.1.0`). The touch-only design that is to replace it is in
[controls-ux.md](controls-ux.md), planned for [v0.2.0](v0.2.0.md).

What `src/doomgeneric_disc.c` does with the player's keys and touch. "Logical" coordinates are
what the user sees, 0..359 from the top left; the touch panel reports them rotated by 180°.
The picture is 320×200 at logical (20, 80): the band above it is y < 80, the band below it
y ≥ 280.

## Keys

Single and double presses reach the app only after the gesture ends, as a press and a release
together. The app holds such a key down for 80 ms, so Doom sees it for a few tics. A hold
arrives in real time.

| Key | Single | Double | Hold |
|---|---|---|---|
| Play | use; select in menus; yes in a prompt | next weapon | fire, while held |
| Vol + | up (walk a step; menu up) | — | strafe right, while held |
| Vol − | down (step back; menu down) | — | strafe left, while held |
| Power | Escape: the menu, back | — | the supervisor's: ends the app |

## Touch

One finger. A touch shorter than 400 ms that stays within 10 px is a tap.

**In the game** (a level, no menu, not the title's demo):
- **Below the picture (y ≥ 280) a touch fires,** from the moment it lands until it lifts: hold
  for continuous fire. A short touch still fires once (the release waits 80 ms, so Doom sees
  it). Moving that finger does nothing.
- **On the picture and above it, a drag is a stick** anchored where it began.
  - Vertical: past 12 px it walks forward (up) or back (down).
  - Horizontal: past 6 px it turns, gently near the anchor and quickly at the edge. It is
    posted as Doom's mouse turn: 16 per tic at 30 px and 116 at 100 px, where a key turn is 80.
- **A tap** uses on the picture (doors, switches; after death, a new start) and toggles the
  automap above it.
- The panel takes one finger, so fire and turn by touch cannot go together: Play hold fires
  while a drag turns.

**Elsewhere:**
- **In a menu:** a tap above y = 140 moves up, from y = 220 moves down, and between them
  selects (and answers yes).
- **On the title, an intermission or a text screen:** a tap selects, as Play does; on the
  title it opens the menu.

## Settings

doomgeneric never loads or saves its configuration (`#if ORIGCODE` in `m_config.c`), so these
are set in code:
- **Always run:** `joybspeed = 29`, the vanilla way.
- **Next weapon:** bound to `]`, which only the app sends.

## Save and load

Through Doom's own menu (Power opens it): **Save Game**, then Play three times — open the
slots, pick one (Play's `y` becomes the slot's name, "Y"), and save ("game saved."). Saving
over a slot again adds a `Y` to its name. **Load Game**, then Play twice. The saves live in
the app's own `.savegame/` folder, so each game keeps its own. No key gesture for them, by the
owner's choice (2026-12-19). If a save fails (a full or read-only card), Doom says "game not
saved." and the slot keeps what it had (from v0.1.1).

## Known problems

Found by reading the code on 2026-12-23 ([controls-ux](controls-ux.md#problems-in-the-current-code)):
- Menus get no left or right, so sliders only go up: the volume cannot be lowered.
- A small sideways drag (7–10 px) can turn and then use, or open the map, on release.
- Play's hold and the bottom band press the same fire key: releasing one stops the other's fire.
- Walking jumps from standing to a full run.

## Checked

In the emulator on 2026-12-19 (stock V2.73 guest, emulator `18a3473`), the layout above, each
confirmed by a shot and by `doom.log`: a short touch below the picture fired once (ammo
50 → 49); a 2 s hold there fired five times (49 → 44); a tap on the picture was a use; a drag
up walked forward; Save Game with three Plays wrote slot "Y" ("game saved."), and Load Game
with two brought the ammo back from 42 to 44.

Earlier the same day (emulator `97a070c`, the first layout, where a tap on the picture fired
and below it used):
- three taps from the title to E1M1;
- a drag up walked forward;
- a drag right turned;
- a tap fired (ammo 50 → 49);
- the top band opened and closed the automap;
- the bottom band sent use (no door in front);
- in the menu, two bottom taps moved down two items.

On the owner's player on 2026-12-19, the layout above works, per the owner, who keeps it as it
is for now. The thresholds stay as they are; step 7 may tune them ([plan](plan.md)).

## Notes from the player

- 2026-12-19, the owner, after the first game: firing by a tap **in the bottom area**, not on
  the game's picture, would be more convenient. Done the same day: the bottom band fires and a
  tap on the picture uses.
- 2026-12-19, the owner: save and load through the menu are enough for now; no key gestures.
- 2026-12-19, the owner, after playing the new layout: it works; keep it as it is for now.
