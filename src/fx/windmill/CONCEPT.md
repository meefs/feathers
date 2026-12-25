# Windmill — concept

## Control concept
The player is controlling **a windmill their sound blows on**. The sound is the wind: the louder it plays, the
harder it blows, and the mill's sails turn. The sails have weight. They take a while to get going, they keep turning
after the wind drops, and they coast to a stop when it is gone. The sound passes through the turning sails on its way
to you. Each sail that crosses it cuts it, the whole mill circles it around your head, and the sail tips throw its
pitch up and down as they come towards you and swing away. So a quiet passage barely stirs the mill, a loud one
spins it into a fast flutter, and a stop leaves it slowing down through the tail. Spun fast enough, the cutting
becomes a buzz with its own pitch, a whirr under the sound.

It is also a chopper. With hard sails it gates a bass into stabs. With Steps, the wind spins the mill up a ladder of
the song's grid rates (a chop every quarter, eighth, sixteenth, thirty-second, or their triplets), each chop landing
on the grid. So playing harder throws a wobble from quarters into sixteenths and back as it settles, the way a
dubstep bass's LFO jumps between rates. Its turning is offered as modulation, to drive other devices from the same
rhythm.

- **The wind** (what turns the mill):
  - Wind: how hard the sound's loudness pushes.
  - Gust: how hard each light shoves the sails. A light comes from Marble Run's feeds, each its own toggle:
    - Hits: every onset in the input.
    - Notes: every note played into the lane.
    - Clock: every Rate on the song's grid, or with Poisson at random, Rate apart on average. This is the
      master strip's Clock, as on Wax.
  - Trig: the house trigger, a gust on demand.
  - Breeze: a steady wind that keeps the mill turning even when the sound doesn't blow.
- **The mill** (how it turns):
  - Mass: how long the sails take to spin up and coast down.
  - Drag: how fast the turning dies once the wind drops, and so how fast a given wind can spin it.
  - Top: the fastest the mill can turn, from a slow sweep to an audio-rate buzz. With Track on, Top's buzz is tuned
    to the note you play.
  - Governor: a mill's centrifugal governor holding the sails to a steady speed. At 0 the wind alone decides. As it
    rises, the speed is pulled towards one sail pass per Clock step. At its top the sails are locked to the grid,
    each chop landing on a line; the wind then only chooses the rung (with Steps) and blows the Whoosh.
  - Steps: the Governor's name chip, reading Governor and, pressed, Steps (as Mix's reads Dub). On, its target is no longer the one Clock rate but the rung of the grid ladder
    nearest the speed the wind would spin it to: 1/1, 1/2, 1/4, 1/8, 1/16 or 1/32, with Triplet their triplets,
    up to Top. The mill climbs from rung to rung over Mass, so a heavy mill slides between rates and a light one
    snaps. The rates count sail passes, not turns, so changing Sails never changes the rhythm.
  - Brake: a switch. While it is on, the mill brakes to a stop whatever the wind does.
- **The sails** (what the turning does to the sound):
  - Sails: how many there are, from 2 to 8.
  - Cut: how much a passing sail blocks the sound, up to all of it.
  - Width: how wide a sail is. Narrow sails are short ticks of shadow, wide ones nearly close the gap between them.
  - Edge: how sharp a sail's edges are, from a smooth, swelling tremolo to a hard square gate. At its top a cut is
    a stab, softened only by a fraction of a millisecond so it never clicks.
  - Shade: what a sail does to the sound, Gate or Filter. Gate mutes it. Filter darkens it through a resonant
    lowpass that closes as the sail crosses, the wub of a wobble bass, with Reso its resonance (Filter only).
- **Around you**:
  - Circle: how far the sound circles your head as the mill turns, later and duller in the far ear, as Marble
    Run's Binaural places a marble.
  - Doppler: how far the sail tips bend the pitch as they come and go.
- **Modulation out**: the mill publishes its turning for routes to other devices (on the card, one row of three chips,
  Chop, Spin and Speed):
  - Windmill Chop: how open the sails are, 0 to 1, the same shape that cuts the sound, sample by sample.
  - Windmill Spin: the sails' angle, -1 to 1, one cycle per sail pass.
  - Windmill Speed: how fast it turns, 0 to 1 of Top.
- **The mill's own sound**:
  - Whoosh: the air each sail cuts, a swish of noise on every pass, as loud as the wind. It is the sound's wind
    only, so Breeze alone makes no whoosh and the mill falls silent with the sound.
  - Creak: the wooden gears groaning and clicking at slow speeds, gone when the mill is still.
- **What only shapes the result**:
  - HP Wet and Sub Thru, in one cell: the house's highpass on the wet.
  - Mix, its name a Dub chip as on Wax.
  - Seed: the gusts' spread and the wind's turbulence.

The picture is the windmill seen from the front, drawn from the engine. Its sails stand at the engine's own angle.
Each sail darkens while it covers the sound. Streaks of wind blow in from the side, as many and as fast as the wind.
A speed gauge under the mill shows the speed on a log scale, with Top and the Governor's target marked on it, and
with Steps the ladder's rungs, the one held lit. The card's controls are Shade and Top above the picture, Wind, Cut,
the Governor (its Steps chip) and Mix (its Dub chip) under it, then the Trig, Hits, Notes and an Edge pill; the
window has every control in labelled groups (Wind, Around You, The Mill's Sound, The Mill, Sails) and the master
strip (Seed and the Clock, HP and Sub Thru, Mix).

## Main usage story
1. Put Windmill on a pad, a vocal or a guitar, around half Mix.
2. Play: soft notes barely turn the sails, and a loud phrase spins them up. The sound flutters faster the harder you
   play, and when you stop, the flutter slows down through the tail. Set how heavy the sails are with **Mass** and
   how fast they coast down with **Drag**.
3. Set **Sails** and **Width** for the flutter's shape: two wide sails for a slow swell, eight narrow ones for a
   ticking shimmer. Turn on **Shade** for a softer, darkening cut.
4. Raise **Circle** so the sound circles your head as the mill turns, and **Doppler** for a rotary-speaker wobble.
5. On drums, turn on **Hits** and raise **Gust**: every hit shoves the sails, so a busy fill spins the mill up and
   a breakdown lets it coast.
6. For a rhythmic flutter, raise **Governor** and set the **Clock** to a beat: the sails turn once a beat, and the
   wind leans on them so loud passages push them off the grid.
7. On a dubstep bass, set **Cut** full, **Edge** high and **Shade** to Gate for stabs, or Filter with some
   **Reso** for the wub. Turn **Governor** to its top with **Steps** on: the bass chops on the grid, and playing
   harder (or a **Gust** on **Notes**) climbs it from eighths to sixteenths and lets it fall back. Route **Windmill
   Chop** to a second bass's volume or a reverb's send so they move in the same rhythm.
8. Turn **Top** up for an audio-rate buzz. With **Track** on, the buzz is tuned to the note you play.
9. Press **Brake** for a stop on cue, and add **Whoosh** and **Creak** for the mill itself.

## Design notes (engine)
- **The rotor is one equation.** Its angular speed follows
  d omega / dt = (wind torque + gusts + governor - drag(omega)) / Mass, integrated per sample in double. The angle
  is kept unwrapped modulo a full turn, so neither the picture nor the cut ever jumps.
- **Wind torque** comes from the input's envelope (a fixed attack and release, the Wind gain) plus Breeze. A gust
  is a short torque impulse whose area is Gust. Drag is linear plus quadratic, so a given wind settles at a speed,
  and Top scales the whole law so that full wind reaches Top.
- **The governor** blends the free law with a pull toward its target speed over tau = Mass / 2, Governor its share,
  and adds a phase term, weighted Governor squared and critically damped against that pull, that pulls each pass onto
  the song position's grid lines, so a reload or a transport jump lands on the same chops. That phase is derived from
  the song position, not stored.
- **The cut** is a gain (Gate) or a resonant SVF lowpass's cutoff (Filter) driven by the sail phase
  frac(Sails x angle / 2 pi): a window of Width whose edges run from raised-cosine to square by Edge, depth Cut.
  The square edge is a ramp of at least ~0.3 ms, so even the hardest stab has no step. At audio rate it is
  amplitude modulation, which is where the whirr comes from.
- **Steps** quantises the governor's target. The rung is chosen from the wind's free equilibrium speed with
  hysteresis (a rung is left only once the free speed is two thirds of an octave from it, past the midpoint toward
  the next by a third of the gap), so a steady
  sound doesn't flicker between rates. Once locked, the phase term pins each sail pass to its rung's grid lines.
- **Modulation out** is `kOutputs` with `ModOps`, as Chorus publishes its sweep, and with `renderWindow`, as the
  LFO hands its curve: each output gives the host every sample of the control tick (`device/tick_window.h`), so a
  route to a control another device reads per sample (a gain, a send) follows the chop's own edges, not a ramp
  between ticks. To make the curve exact, the rotor advances in the tick: it integrates the tick's 64 samples of
  angle from the wind it knows, and the sound reads the same angles, so what is published is what cut the sound. A
  gust heard in the sound reaches the rotor at its next computed sample, a tick later at most. On a host that does
  not tick it, the sound advances the rotor itself. There is one mill per lane: no Poly.
- **Circle and Doppler** read one delay line per ear, four-point Hermite past a sample and a straight line under
  one, so at no delay it is the sound itself, to the bit, and the wet is never late against the dry. The tips' place
  sets both ears' delay, and the angle the far ear's interaural delay, dip and head shadow, as in Marble Run's
  Binaural.
- **Silence is exact.** Whoosh is scaled by the sound's wind, not Breeze, and Creak by its slowness times the wind. So when
  the input stops, the output decays to exact zero while the sails may still be turning.
- **Not stored:** the rotor's speed and angle. They are the state of the sound passing through, as an envelope
  follower's is. With the Governor at its top, the angle is derived from the song position.
