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
| `V` | Sound on/off (saved in `~/.config/cardputer-dice/settings.txt`) |
| Fn+S / Fn+D | Device speaker volume −/+ 5% (PipeWire `wpctl`) |
| Fn+1 / Fn+2 | **Debug:** next roll's kept d20s land on 1 / 20 (one shot, press again to cancel; not on the help page) |
| Tab | Roll history |
| Esc short / long | Back / quit app |

- **No flat modifier** in v1.
- Pool is **kept** after a roll.

## Results
- Advantage/disadvantage applies to d20s only; tray shows **both** d20s with the dropped one dimmed.
- Nat 20 green, nat 1 red, plus a brief screen-edge flash.

## Animation
- **Flat dice never move.** A roll spins the numbers on their faces like a slot machine
  (fast at first, slowing to ~220 ms per change) and lands after ~0.9 s (~0.6 s after a shake).
- While shaking (IMU models), numbers spin continuously; the roll lands ~0.3 s after motion stops.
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
- **3D comes in the next iteration.** Prototype: real polyhedra (tetrahedron, cube, octahedron,
  pentagonal trapezohedron, dodecahedron, icosahedron), orthographic projection, back-face culling,
  one-light flat shading, number on the face toward the viewer; tumble rotates the same model.
  First pass still "feels off": revisit proportions, d4 vertex numbering, number legibility at
  18–26 px, camera tilt, and palettes. Saved in `docs/prototypes/dice-3d.html`.

## Open
- Verify on device: two-key chords (digit + F/X) register without ghosting on the TCA8418 matrix.
