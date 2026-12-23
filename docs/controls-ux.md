# Touch-only controls: analysis and design

Date: 2026-12-23. A design: nothing here is built or played yet. [controls.md](controls.md) is
what the app does now; the work is planned in [v0.2.0](v0.2.0.md).

## The owner's requirements

- **Gameplay by touch alone.** The physical buttons are uncomfortable during play. No action
  in a level may need them: no Play to fire, no Volume holds to strafe, no Play double for the
  next weapon.
- **Buttons for menus:** Vol+ and Vol− move, Play selects, Power opens the menu and goes back.
  Power hold stays the supervisor's exit.
- **Experience so far:**
  - The owner recalled an earlier layout with movement in the lower area and firing by a tap
    on the picture: convenient in parts, but the finger hid the view. The recorded first layout
    ([controls.md](controls.md#checked)) differs in detail; the feedback stands on its own.
  - Firing in the bottom band (the current layout) was the owner's own wish.
  - Neither layout keeps the view clear while moving and firing.
- **Save and load stay in the menu.** No gestures for them.

## Constraints

- **One contact.** The panel reports one finger, so two sticks, or a stick plus a fire finger,
  cannot be the design.
- **The round screen.** The picture is 320×200 at (20, 80), leaving an 80 px band above and below
  it. The circle narrows the lower band:

  | y | Visible x |
  |---|---|
  | 280 | 30–330 |
  | 300 | 46–314 |
  | 320 | 67–293 |
  | 340 | 97–262 |

  The upper band mirrors it. A finger covers more than its point, and transparent controls do
  not stop it from hiding the scene.
- **Key timing.** Single and double presses arrive after the gesture ends; holds arrive at once.
  Without key actions in a level, the gesture delay no longer matters there.
- **The engine stays upstream's** unless the platform layer cannot do the job. Integer
  arithmetic in our code.
- **No configuration file.** doomgeneric compiles it out. `doom.args` is already read at start,
  so settings can be options there, as `-sfxgain` is.

## What the engine offers

Read in `third_party/doomgeneric/doomgeneric/` (`g_game.c`, `m_menu.c`, `p_pspr.c`):
- **Mouse axes.** `G_BuildTiccmd` adds the mouse's `mousey` to the forward speed and turns by
  `mousex * 8` angle units; with `key_strafe` (Right Alt) held, `mousex * 2` becomes sideways
  speed instead. Forward and side speeds are clamped to 50. Each mouse event replaces the
  previous values. `G_Responder` scales both axes by `(mouseSensitivity + 5) / 10`, which is ×1 at
  the default 5. So proportional walking, turning and strafing need no engine change.
- **Key speeds:** walk 25, run 50; turn 640 per tic, 1280 when running.
- **Menu state** the platform can read: `menuactive` (`doomstat.h`), and the globals
  `messageToPrint`, `messageNeedsInput` (a yes/no prompt) and `saveStringEnter` (typing a save
  name) in `m_menu.c`. The platform can send Enter, `y` or nothing by context, without engine
  changes.
- **Pause and the menu.** In single player an open menu stops the world (`P_Ticker`), but not
  the music; only Doom's Pause key pauses the music. The automap stops nothing.
- **Autoaim.** `P_AimLineAttack(mo, angle, 16*64*FRACUNIT)` sets `linetarget` to the monster in
  front; the hitscan weapons use the same test (`P_BulletSlope`).

## References

Read on 2026-12-23. They show practice elsewhere, not what is best on the DISC.

| Source | What it does | What we take |
|---|---|---|
| id Software's Doom Classic for iOS (source release) | One combined move-and-turn stick, or two sticks, or a rotor; movable controls. Axes with a dead band, a proportional response and a clamp. A control keeps its touch until release, even outside its bounds. | One combined stick, a touch owned until release, a bounded response. Not the multitouch layouts. |
| DOOM / DOOM II update for iOS, 2020-09-03 | Gestures and double taps replaced by onscreen buttons; looking around while holding fire; no turning momentum. | Fire must allow aiming; turns stop when the finger does. |
| Delta Touch (its product page) | Customizable touch controls, extra buttons, controllers, gyro aiming. | Let the layout and sensitivity be chosen; the phone's hardware is not ours. |
| Xbox Accessibility Guideline 107, Input (Microsoft, now archived) | Large, spaced, adjustable touch targets and sensitivity; preset layouts; alternatives to hard gestures. Activation on release by default, with firing as an example where touch-down activation is essential. | Few large targets, fire on touch-down, everything else on release. |

Links: [hud.c](https://github.com/id-Software/DOOM-iOS/blob/master/code/iphone/hud.c),
[iphone_loop.c](https://github.com/id-Software/DOOM-iOS/blob/master/code/iphone/iphone_loop.c),
[iphone_async.c](https://github.com/id-Software/DOOM-iOS/blob/master/code/iphone/iphone_async.c);
[the 2020 update](https://bethesda.net/en-US/news/doom-and-doom-ii-update-september-3);
[Delta Touch](https://opentouchgaming.com/delta-touch/);
[XAG 107](https://learn.microsoft.com/en-us/xbox/accessibility/xbox-accessibility-guidelines/107).

## Problems in the current code

From [doomgeneric_disc.c](../src/doomgeneric_disc.c), by reading:

| Problem | Effect |
|---|---|
| A drag walks once it is 12 px up or down, and always-run is on. | Stopped or running at full speed, nothing between: hard to approach a door or edge. |
| A touch in the bottom band fires, and its movement is ignored. | No aiming, advancing or retreating while firing. |
| Turning starts past 6 px, but a touch stays a tap up to 10 px. | A small sideways drag turns, then uses (or opens the map) on release. |
| The turn grows with the square of the drag, with no cap. | Long drags turn far faster than a key turn. |
| Play's hold and the bottom band both press the same fire key. | Releasing one stops the fire the other still holds. Vol± taps and the touch stick share the walk keys the same way. |
| Play sends use, Enter and `y` together. | `y` goes into save names ("Y", "YY", …). |
| Menus get up, down and Enter, never left or right. | Sliders only go up: the volume cannot be lowered. |
| A touch's context is taken at touch-down, and nothing cancels held actions when it changes. | A walk or fire held into a menu, a load or a death may outlive it. Not seen on the player; to be checked. |

`v0.1.1`'s input core ([v0.2.0 plan, step 4](v0.2.0.md#4-the-input-core-the-designs-problem-list-review-2)) fixed
the third, fifth, sixth, seventh (by Vol± held) and eighth rows. The first, second and fourth are
the new layout's ([controls](controls.md#known-problems)).

## The proposed layout

### The lower band: Move and Move + fire

The band is split into two start regions for the one contact:

| The touch starts in | Until it lifts |
|---|---|
| Move | up and down walk forward and back, left and right turn |
| Move + fire | the same, and it fires from touch-down |

- The region is fixed at touch-down: crossing into the other region changes nothing, and
  leaving the band (onto the picture) keeps the stick working.
- Lifting ends movement, turning and fire. A short touch in Move + fire still fires once.
- Switching between moving and moving with fire needs a new touch. This is the layout's main
  cost; the player evaluation decides whether it is acceptable.

### Starting values

To tune on the player; these are only where the prototype starts.

| What | Start | Why |
|---|---|---|
| Regions | the band below the picture split at x = 180: Move on the left, Move + fire on the right; `-mirror` swaps them | each half is 150 px wide at the top of the band, 110 px at y = 320 |
| Stick anchor | where the finger lands, with y limited to 300 or less | room to pull back before the rim |
| Walk | dead zone 4 px; speed in proportion to the pull, full run (50) at 24 px; sent as `mousey` | today 12 px jumps straight to a run; the band is 80 px tall |
| Turn | dead zone 6 px; today's curve (30 px → 16, 100 px → 116); capped at 160, which is 1280 per tic, the key turn when running | bounded and predictable |
| Sensitivity | compensated for Doom's mouse sensitivity, so the menu slider does not change walking or turning | the slider is meant for a mouse |
| Settings | `doom.args` options: `-mirror`, `-turn <percent>`, `-walk <px to full speed>` | no configuration file; documented like `-sfxgain` |

### Other actions

| Action | Proposal | Alternative |
|---|---|---|
| Use (doors, switches, respawn) | a tap on the picture, as now: the picture has no drag in this layout, so a tap there is unambiguous | the upper band |
| Map | a tap on the left half of the upper band | — |
| Next weapon | a tap on the right half of the upper band | a weapon panel that opens there |
| Title, intermission, text screens | a tap anywhere continues, as now | — |

Taps act on release; fire acts on touch-down. Draw the stick's anchor, its pull and the fire
state in the bands, outside the picture, in shapes as well as color.

### Buttons

| Button | In a level | In a menu |
|---|---|---|
| Play | Pause (proposal: the player's own Play/Pause), or nothing | select; Enter or `y` by context, no stray `y` in save names |
| Vol+ / Vol− | the loudness, or nothing (an owner decision) | up and down; held on a slider: right and left |
| Power | the menu | back |
| Power hold | the supervisor ends the app | the same |

## Alternatives

- **Strafing.** Horizontal pull turns; there is no sideways step. The prototype leaves strafing
  out. If the evaluation shows it is needed, a strafe mode can hold `key_strafe` while posting
  `mousex`, with no engine change.
- **Auto-fire on a target** (an assist): in Move, fire while `linetarget` is in front. One
  contact would then move, aim and fire. It changes the game: ammunition goes on any target in
  line, and melee and rocket weapons need their own rules. An owner decision; not in the
  prototype unless asked.
- **Latched fire:** a toggle that keeps firing across touches. It wastes ammunition when
  forgotten and needs cancelling on the menu, death and load. Not in the default.
- **The current layout** stays available as `-controls classic` while the two are compared;
  whether it ships with v0.2.0 is decided after the evaluation.

## Acceptance

| Area | Check |
|---|---|
| Touch only | Start a game, move, turn, fire, open a door, change weapon, open and close the map and respawn, with no button in the level. |
| One contact | Advance and retreat while tracking a target and firing, in one touch. |
| Ownership | Crossing regions changes nothing; lifting stops what the touch held; a quick new touch does not inherit an old release. |
| Precision | Approach a door, pass a narrow corridor and correct the aim slightly without a forced run. |
| Context changes | Open the menu while moving and firing, load a save, die and respawn: nothing stays held and nothing is confirmed by accident. |
| Buttons | In a level, no button moves, turns, fires, uses or changes the weapon; menus and Power work. |
| Menus | Sliders go both ways; a save name gets no stray `Y`. |
| The screen | Every target is inside the circle; the feedback stays visible; normal play rarely needs a finger on the picture. |
| Exit | Menu Quit, SIGTERM and Power hold return to stock as before. |

On the player, compare the two layouts on the same short tasks: tasks done, stray shots and uses,
overshoot, how often the finger moves back, how much of the view it hides, and fatigue. The
numbers above follow those observations, not the emulator's timing.
