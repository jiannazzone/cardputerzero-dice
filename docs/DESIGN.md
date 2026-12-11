# Dice roller — UX decisions (2026-12-10)

## Layout (320 × 170)
- Option B: dice tray on the left, **narrow result panel on the right (~1/5 width, ~64 px)** with the big total.
- Bottom strip: 7-cell key legend for keys 3–9 (d4 d6 d8 d10 d12 d20 d%); cells for dice in the pool are lit and show their count.
- Legend cells evenly spaced for now; align to the physical keys after a device check.

## Controls
| Input | Action |
|---|---|
| Tap 3–9 | +1 of that die (applied on key **release**, so a chord doesn't also add one) |
| Hold 3–9 + `F` / `X` (no Fn) | +1 / −1 of that die per press |
| `A` / `D` | Toggle advantage / disadvantage (d20s only) |
| Enter / Space | Roll (re-roll the same pool) |
| Shake (IMU models) | Roll |
| Backspace | Clear pool |
| `S` | Save the current dice as a named preset (name prefilled with the formula; same name overwrites) |
| `L` | Preset list: `F`/`X` move, Enter load, Backspace twice delete |
| `M` | Help page listing every key ("M help" always shown under the total) |
| `E` | Entropy view (what fed the last roll) |
| `O` | Settings (dice look, dice colour, sound): `F`/`X` move, `Z`/`C` change the value (no Fn) |
| `V` | Sound on/off (saved in `~/.config/cardputer-dice/settings.txt`) |
| Fn+S / Fn+D | Device speaker volume −/+ 5% (PipeWire `wpctl`) |
| Fn+1 / Fn+2 | **Debug:** next roll's kept d20s land on 1 / 20 (one shot, press again to cancel; not on the help page) |
| Tab | Roll history |
| Esc short / long | Back / quit app |

- **No flat modifier** in v1.
- Pool is **kept** after a roll.

## Results
- Advantage/disadvantage applies to d20s only; tray shows **both** d20s in the order they were
  rolled (the kept one can be either side; ties pick a side at random), and the dropped one is
  dimmed only once the dice land. Nothing (dropped die, crit colours) is revealed mid-roll.
- Nat 20 green, nat 1 red, plus a brief screen-edge flash.

## Animation
- **Flat dice never move.** A roll spins the numbers on their faces like a slot machine
  (fast at first, slowing to ~220 ms per change) and lands after ~0.9 s.
- While shaking (IMU models), dice spin continuously. The roll fires ~0.15 s after the device goes
  still; the landing carries the shake's spin on and slows it over ~0.45 s (~0.6 s in all).
- A first attempt with dice flying and bouncing around the tray looked chaotic with flat
  outlines and was dropped. **Movement and physics belong to the 3D look** (next iteration).

## v1 extras
- Roll history (Tab), saved presets (S / L), help page (M), entropy view (E), sound (V).
- Sound is synthesized in code (no audio files) and played with miniaudio (PipeWire/Pulse or
  ALSA on device, CoreAudio in the simulator): a rattle click per die on every number change
  (up to 5; random delay, level, variant, and ~1 in 4 skipped), one knock per die when the roll
  lands (up to 8, cascading). Pitch follows die size: d4 highest ... d20 lowest (d% = d10). A rising
  chime for a nat 20 / low tone for a nat 1 after the last knock, and a tiny tick for key actions.
- Presets store **dice only** (advantage is chosen per roll), up to 30, in
  `~/.config/cardputer-dice/presets.txt` (one `name<TAB>d4,d6,d8,d10,d12,d20,d%` line each).
- Pages (help, presets, history, entropy, name entry) are modal: keys act on the page only;
  Esc closes; Enter from help/history/entropy still rolls.

## Dice look
- **User setting: Flat or 3D.**
- **v1 ships Flat** (outlines: triangle d4, square d6, diamond d8, kite d10, pentagon d12,
  hexagon d20, d% as two d10s; big number centered; kept d20 teal, dropped one dimmed).
- **Dice colour** (Settings page, `O`, saved as `color=`): one named palette for every die
  (teal default, bone, red, amber, blue, violet, rose, onyx), cycled with Z / C and
  previewed live as a d20 in the current look. 3D uses its shading and number colour; flat uses its
  outline/number colour. Unrolled dice show a muted version. Crits (green / red) and the dropped d20
  (grey) keep fixed colours; red dice get a near-black nat 1 with red numbers, onyx gets gold
  numbers so it never reads as the dropped die. Palettes live in `app/src/model/dice_colors.h`.
- **3D is the default look** (Settings page, `O`: Dice look 3D / Flat, saved as `look=` in
  settings.txt). In the tray each die tumbles in place about a random axis, slows, and turns to
  its result; while shaking they spin continuously. Colours: unrolled dice muted, normal teal,
  nat 20 green, nat 1 red, the dropped advantage d20 dark grey. Smooth on the device.
  The hidden "3D lab" (`DICE_LAB=1`) shows one large die, any of the seven (keys 3-9).
  - Real polyhedra (convex hull of the vertices), orthographic view, flat shading from one light,
    darker edge lines; front faces never overlap, so no depth sorting.
  - Numbers are real font glyphs (Montserrat 28) rendered once into alpha bitmaps and painted onto
    each face with the exact affine map of that plane (4x supersampled). LVGL's software renderer
    can't skew images, hence our own painter (~40 lines).
  - Each number is fitted to its face: the largest size and a small shift along its reading
    direction that keep its corners a margin (0.2 x inradius) inside every edge; all numbers on a
    die then share the smallest of those heights, like a real die. 6 and 9 are underlined.
  - Numbering: d4 corners 1-4 (read at the top corner); d6 opposite sum 7, 1-2-3 counter-clockwise;
    d8 opposite 9; d10 0-9, evens round one pole, odds round the other, opposite 9; d12 opposite 13;
    d20 opposite 21 with 2/8/14 around the 20; d% a d10 printed 00-90. Remaining choices take the
    arrangement with the most even corner sums. Numbers point at a corner (triangles, pentagons),
    an edge (d6) or the pole (d10 kites).
  - Rest pose: result face toward the viewer with its number upright, tipped back by a per-die tilt
    (d20 12 deg: its neighbours are only 41.8 deg away) and turned slightly; d4 rests point-up,
    turned 30 deg so two faces show. A roll spins on a random axis, slows, and slerps into that pose.
  - Superseded first attempt: `docs/prototypes/dice-3d.html`.

## Open
- Test on a Lite (no IMU) unit.
- d% numbers are small on the 3D d10 faces.
- Application Store listing: fill the `app-builder.json` store fields and take screenshots.
