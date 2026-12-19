# Controls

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
- **A drag is a stick** anchored where it began.
  - Vertical: past 12 px it walks forward (up) or back (down).
  - Horizontal: past 6 px it turns, gently near the anchor and quickly at the edge. It is
    posted as Doom's mouse turn: 16 per tic at 30 px and 116 at 100 px, where a key turn is 80.
- **A tap** fires in the picture, toggles the automap above it, and uses below it (doors,
  switches).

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

## Checked

In the emulator on 2026-12-19 (stock V2.73 guest, emulator `97a070c`), each confirmed by a
shot and by `doom.log`:
- three taps from the title to E1M1;
- a drag up walked forward;
- a drag right turned;
- a tap fired (ammo 50 → 49);
- the top band opened and closed the automap;
- the bottom band sent use (no door in front);
- in the menu, two bottom taps moved down two items.

On the player, gesture timing and the thresholds above are still to be tuned
([plan](plan.md), step 7).

## Notes from the player

- 2026-12-19, the owner, after the first game: firing by a tap **in the bottom area**, not on
  the game's picture, would be more convenient. Not changed yet, by the owner's choice; it
  belongs with step 7's tuning.
