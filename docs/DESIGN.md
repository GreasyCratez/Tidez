# Tidez: design (brief of 2026-12-17)

Modelled on the **Intrepid Audio Crossflow** ("tremolo & expression pedal", manual v1.2, `briefs/Crossflow-ref/`).
Name **Tidez** (two tides crossing; the user may rename), uid `Tdez`, slug `tidez`, effect, BENT **GC-89**.
Our own code and art; the manual is reference only and is never shipped.

## What the pedal is (manual, our readings in [brackets])

- Analog VCA stereo tremolo, digitally controlled (RP2040-style MCU). 9 trem shapes + RND ("random rests").
- TREM RATE 0.2-25 Hz free; tap-synced ratios 1:1, 3:4, 2:3, 1:2, 1:3, 1:4, 1:6, 1:8 (0.5-80 Hz). DEPTH CCW = off.
- EXP OUT = an expression pedal for another pedal (heel/toe). Alt (hold TAP): source TREM or LFO.
- VOLUME unity at noon, +10 dB max. Alt: STEREO phase of the right channel 0-359 deg (noon = 180, ping-pong).
- A/B ENDPOINTS: snapshots of RATE, DEPTH, EXP OUT; a knob is "enabled" (its LED lit) when A != B. Tap A/B = recall
  (tap again = Live). Hold = save "what you hear". Hold both = swap. Hold CLEAR = clear. A moved knob overrides the recall.
- LFO = the morph between A (bottom of the wave) and B (top). 8 shapes: log/lin/exp ramp, log/lin/exp tri, sine,
  square; RND = per-parameter sample & hold between A and B; SEQ = 8-step sequencer.
- LFO RATE = A-to-B time, 0.4-30 s free; synced 32, 16, 12, 8, 6, 4, 3, 2, 1.5, 1 beats (0.1-64 s).
- TRIGGER MODES: NON STOP (runs until pressed again, returns to the pre-trigger state), ROUND TRIP (A>B>A, hold),
  ONE WAY (A>B, hold; next press goes back), JUMP A/B (no morph, jumps), MOMENTARY (no LED: runs while held).
  A press while running returns to the start (non stop, round trip, one way). From Live it jumps to A first.
  Synced: starts on the next beat. SEQ and RND lock NON STOP.
- TAP SYNC: TREM RATE and/or LFO RATE follow the tap / clock. Tap 100 ms-2 s; a single tap re-syncs the beat.
- SEQ: 8 steps of TREM SHAPE / RATE / DEPTH / EXP OUT, stepped (no glide) at LFO RATE; CLEAR(STEP) picks a step,
  A(+) saves to it, B(-) removes the last; 1-8 steps; depth 0 = a silent-trem step. Same 2:3 / 3:4 ratio on adjacent
  steps keeps the trem pattern running.
- 4 presets (PRESET button cycles, hold to save; Live when none lit). BYPASS hold = cycle presets. TAP hold = alt.
- Bypass: buffered (or relay); EXP stays active while bypassed. MISO default, SISO option. External clock / CV in.

## What the MPC version does

| Pedal | Tidez |
|---|---|
| hold A / hold B to save | SAVE A / SAVE B keys (deck), + A/B taps as on the pedal |
| hold A+B swap, hold CLEAR | SWAP and CLEAR keys |
| EXP / CV out jack | **EXP DEST** (ours): the EXP OUT signal drives a built-in second pedal: Off / Lowpass / Highpass / Pan / Drive. It sits on the wet path, so BYPASS is the dry signal bit for bit (changed 2026-12-17: the house clean-bypass rule wins over the jack staying live) |
| tap / external clock | TAP key + **CLOCK** MPC (song tempo + phase-locked to the beat grid) or Tap |
| 4 presets | 4 slots in the plugin state (PRESET key cycles, STORE saves) + the MPC's own programs |
| SEQ knobs-to-step dance | a SEQ page: 8 Q-Link columns (Shape / Rate / Depth / Exp per step) + STEPS; the pedal's A(+)/B(-)/STEP also work |
| analog VCA | VCA, plus **TYPE** (ours): Opto (slow release lag) / Harmonic (low and high bands in opposite phase) |
| fixed edge | **SMOOTH** (ours): 1-25 ms on square / pulse / step edges |
| CV in, relay bypass, globals | not modelled (no jacks) |

Momentary: the MPC has no "held" on a touch key, so MOMENTARY runs while TRIGGER is latched on (like NON STOP).

## Parameters (order permanent once released)

0 Volume (0.5 = unity, +10 dB) / 1 Trem Shape (Saw Up, Saw Down, Shark, Hump, Sine, Triangle, Square, Pulse, Steps, Random)
/ 2 Trem Rate / 3 Trem Depth / 4 Exp Out / 5 LFO Shape (Log Ramp, Ramp, Exp Ramp, Log Tri, Tri, Exp Tri, Sine, Square,
Random, Seq) / 6 LFO Rate / 7 Endpoint (Live, A, B) / 8 Trig Mode (Non Stop, Round Trip, One Way, Jump A/B, Moment)
/ 9 Trem Sync / 10 LFO Sync / 11 Engage / 12 Trigger / 13 Tap (key) / 14 A Key / 15 B Key / 16 Clear Key (STEP in SEQ)
/ 17 Preset (Live, 1-4) / 18 Preset Key / 19 Store Key / 20 Phase / 21 Exp Src (Trem, LFO) / 22-24 Rate A, Depth A,
Exp A / 25-27 Rate B, Depth B, Exp B / 28 Save A / 29 Save B / 30 Swap / 31 Steps / 32-63 S1..S8 x (Shape, Rate,
Depth, Exp) / 64 Input (Stereo, Mono) / 65 Type (VCA, Opto, Harmonic) / 66 Smooth / 67 Exp Dest / 68 Clock (MPC, Tap)
/ 69 Tap BPM / 70 Flow Lamps / 71 Step Lamps / 72 Beat Lamp / 73 Morph Lamps (display) / 74-81 BENT.

Keys are toggles: any change = one press; re-read on a program pick / state load so a load never presses them.
Plugin-made changes (save, swap, recall, slots, tap tempo, endpoint taps) are reported with `audioMasterAutomate`
from `process()`, at most 16 a block, never within 2 s of a reset; display lamps at most 8 a second.

## BENT GC-89: the control board after a bender (RP2040 + DAC + VCA)

Xtal (MCU clock pot: rates sag and wander), Bleed (control-voltage feedthrough: the trem thumps), Bit Rot (DAC bits:
the gain staircases), Starve (VCA rail starved: sputter and squash in the troughs), X-FM (EXP OUT patched back into
the rate CV), Glitch (firmware stalls: phase skips and held gains); switch **Core**: Stock / Overclock (every rate x2,
stepped) / Brownout (random resets); Bend.

## Pages (5 keys), Q-Links vertical

- **PEDAL**: the 3D pedal (left) + deck: TREM (Shape, Rate, Depth, Volume) / FLOW (LFO Shape, LFO Rate, Exp Out, Trig
  Mode) / SWITCHES (Trem Sync, LFO Sync, Trigger, Engage).
- **FLOW**: the same pedal + deck: A (Rate A, Depth A, Exp A) / B (Rate B, Depth B, Exp B) + the flow meter, SAVE / SWAP
  / CLEAR / A / B keys, Endpoint.
- **SEQ**: eight columns (step 1-8: Shape, Rate, Depth, Exp), STEPS, step lamp.
- **MORE** (ours): STEREO (Phase, Input, Type, Smooth) / EXP (Exp Dest, Exp Src) / CLOCK (Clock, Tap BPM) / PRESETS.
- **BENT**: the board, two columns of four, BEND last.

Knob FX (MPC Sample): knobs Shape / Rate / Depth; shift Phase / Type / Volume. Program 0 = plain engaged tremolo.

## Face: real vs ours (3D route, Bugz 0.2.0 tools)

| Part | Crossflow | Tidez |
|---|---|---|
| Box | navy enamel, 5.72 x 4.94 in, landscape, jacks on top | same navy, same proportions, 5 top jacks |
| Knobs | white domed caps on a black skirt, white dot on the skirt; dash rings growing clockwise | the same, real geometry |
| LEDs | orange under RATE / DEPTH / EXP; red row; lamp over BYPASS and TAP | the same, 2D lit LEDs bound to state |
| Buttons | big lit A (orange), grey B, small CLEAR / PRESET / MODE / SYNC caps | the same |
| Boxes | orange-outlined ENDPOINTS / PRESET / TRIGGER MODE, light-blue TAP SYNC | the same |
| Art | two crossing waves drawn in vertical lines, orange to blue, under the wordmark | **spin**: the same line waves are two tides raised by a record-moon (a 45 rising over the crossing) |
| Wordmark | CROSSFLOW, condensed stencil navy | TIDEZ in the same letter style; Greasy.wtf mark by TAP |
| Footswitches | chrome, TRIGGER with a black cap | the same |

## Tests

Bend Off bit-identical; trem rate / depth / phase measured; every trigger mode's path A>B>A measured from the morph
position; SEQ steps; preset slot round trip; keys not pressed by a load; every program finite, not silent, level
within -5..+4 dB (`level_check`), `wet_check`; 30 s stress with random parameters; CPU on the PC.
