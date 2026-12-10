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
| Shift + 3–9 | −1 of that die |
| `A` / `D` | Toggle advantage / disadvantage (d20s only) |
| Enter / Space | Roll (re-roll the same pool) |
| Shake (IMU models) | Roll |
| Backspace | Clear pool |
| Tab | Roll history |
| Esc short / long | Back / quit app |

- **No flat modifier** in v1.
- Pool is **kept** after a roll.

## Results
- Advantage/disadvantage applies to d20s only; tray shows **both** d20s with the dropped one dimmed.
- Nat 20 green, nat 1 red, plus a brief screen-edge flash.

## Animation
- IMU models: dice jitter/spin while shaking, settle ~0.3 s after motion stops.
- Enter, and every roll on the Lite: fixed ~0.6 s tumble.

## v1 extras
- Roll history (Tab), saved presets (letter keys), entropy view, sound (rattle + settle click).

## Open
- Dice look: flat outlines vs faux 3D (undecided).
- Preset save/recall gesture.
- Verify on device: two-key chords (digit + F/X) register without ghosting on the TCA8418 matrix.
