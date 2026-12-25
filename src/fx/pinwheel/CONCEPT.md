# Pinwheel — concept

## Control concept
The player is controlling **a pinwheel their sound blows on**. The sound is the wind: the louder it plays, the harder
it blows, and the pinwheel turns. Its rotor has weight. It takes a while to get going, keeps turning after the wind
drops, and coasts to a stop when it is gone. On the rotor sit three rings of petals, one inside the other, the
**spinners**. Each petal that sweeps past the sound does something to it: cuts it, darkens it, throws it from ear to
ear, crushes it, or catches a slice of it and rolls it. So a quiet passage barely stirs the pinwheel, a loud one spins
it into a fast flutter, and a stop leaves it slowing through the tail. Spun fast enough, the petals become a buzz with
its own pitch.

It is also a chopper. With hard petals it gates a bass into stabs. With Steps, the wind spins the rotor up a ladder of
the song's grid rates (a turn every bar, half, quarter, eighth, sixteenth, thirty-second, or their triplets), each
chop landing on the grid. So playing harder throws a wobble from eighths into sixteenths and back as it settles, the
way a dubstep bass's LFO jumps between rates. Its turning is offered as modulation, sample by sample, to drive other
devices from the same rhythm.

**The rhythm rule.** Top, the Clock rate and the Steps ladder count turns of a rotor. A ring chops Petals times a turn
of its own rotor. A Geared ring's rotor is the pinwheel's spin at Ratio, so it chops Petals x Ratio times a turn of the
spin. Every spinner starts with four petals and Top at 1/4, so out of the box the pinwheel chops sixteenths.

- **The wind** (what turns every rotor):
  - Wind: how hard the sound's loudness pushes.
  - Gust: how hard each light shoves the rotors. A light comes from Marble Run's feeds, each its own toggle:
    - Hits: every onset in the input.
    - Notes: every note played into the lane.
    - Clock: every Rate on the song's grid, or with Poisson at random, Rate apart on average. This is the master
      strip's Clock, as on Wax.
  - Trig: the house trigger, a gust on demand.
  - Breeze: a steady wind that keeps the rotors turning when the sound doesn't blow.
- **The spin** (the SPIN row: the pinwheel's spin itself, and the base every Free spinner is shifted from, OWLTT's
  linked globals; only what you would play):
  - Mass: how long it takes to spin up and coast down.
  - Top, with Track beside it: the fastest it turns, as a grid value — a turn every 1/1, 1/2, 1/4, 1/8, 1/16 or 1/32 of
    the song's grid — and past 1/32 on into Hz, for an audio-rate buzz. With no tempo it reads in Hz. With Track on,
    Top follows the note played.
  - Governor·Steps, with Triplet beside it: holds the spin to a steady speed. At 0 the wind alone decides. As it rises, the speed is pulled
    towards a turn per Clock step. At its top the rotor is locked to the grid, each turn landing on a line; the wind
    then only chooses the rung (with Steps) and blows the Air.
  - Steps: the Governor's name chip, reading Governor and, pressed, Steps (as Mix's reads Dub). On, the target is no
    longer the one Clock rate but the rung of the grid ladder nearest the speed the wind would spin it to: 1/1, 1/2,
    1/4, 1/8, 1/16 or 1/32 a turn, with Triplet their triplets, up to Top. A rotor climbs from rung to rung over its
    Mass, so a heavy one slides between rates and a light one snaps.
  - Brake: a switch. While it is on, every rotor brakes to a stop whatever the wind does.
  - Drag (the right side fader, opposite Wind): how fast the turning dies once the wind drops, and so how fast a given
    wind can spin it. Wind pushes the spin up; Drag holds it back.
- **The spinners**, three, each its own column, each self-contained:
  - On: the spinner's name chip. Off, it does nothing and costs nothing. Spinner 1 starts on; 2 and 3 off.
  - Rotor: Geared or Free.
    - Geared (the default): it turns at Ratio x the pinwheel's spin, phase-locked to it, so on the grid with it.
    - Free: it has its own rotor, blown by the same wind, gusts and Brake, with its own Mass, Drag and Top: the
      spin's shifted by its offsets (0.5 neutral: the spin's own). Each Free rotor's Drag is its own. With the Governor up it
      takes its own rung from its own free speed and locks to that rung's grid lines, so a light spinner can sit on
      sixteenths while a heavy one is still on eighths.
  - Ratio (Geared only): 1/4, 1/3, 1/2, 1, 2, 3 or 4 turns a turn of the spin. Stepped, so whole ratios stay on the grid.
  - Mass, Drag, Top (Free only): this rotor's own, as offsets from the spin's.
  - Petals: 1 to 8, evenly round the ring; 4 to start.
  - Width: how much of each petal's share of the ring it covers. A handle on the picture: the ring, dragged outward
    for wider.
  - Edge: the petal's outline, and the chop is its shape — the picture draws it and the sound is cut by it, one
    function. At the bottom a round petal, a smooth swell; at the top a lotus, an ogee: sides that bow out low on the
    petal, then curve in to meet at a sharp point. The bow rises steeply off the side, a hard chop, so stabs stay stabs;
    every steep part is at least ~0.3 ms, so the point never clicks.
  - Does: what a petal does as it passes, and Depth how much:
    - Gate: the sound's level dips by Depth, down to the shared Floor.
    - Filter: a resonant lowpass closes by Depth, as far as the shared Cutoff says, at the shared Reso; an open petal
      is the sound itself, exactly.
    - Pan: the sound is thrown across the field by Depth, as far as the shared Spread, equal power, and back.
    - Crush: fewer bits (whole ones) and a lower rate, by Depth, in the shared balance of the two.
    - Repeat: each petal catches a slice of the sound as it arrives and rolls it while it covers: a stutter on every
      pass, the slice the shared Slice on the grid, Depth its share against the live sound.
  - The spinners act in turn, 1 then 2 then 3, each on what the one before left.
- **The effects** (the EFFECTS row, OWLTT's linked globals: one setting an effect, shared by every spinner using it):
  - Filter: Cutoff (0.5 neutral, how far a closed petal closes, two octaves either way) and Reso.
  - Crush: Bits/Rate, bits alone at the bottom, rate alone at the top, both at a half.
  - Repeat: Slice, on the grid: 1/64, 1/32, 1/16, 1/8, 1/4.
  - Pan: Spread, how far a full throw goes.
  - Gate: Floor, how far down a closed petal cuts.
  - Each is greyed while no spinner that is on uses its effect: the spinners' Does on the same face wakes it.
- **Around you**:
  - Doppler: how far the tips bend the pitch as they come and go, following the pinwheel's spin.
- **The pinwheel's own sound**:
  - Air: a breath of noise on each petal's leading edge, every spinner that is on, as loud as the sound's wind (a
    breeze alone makes none), so the rotors fall silent with the sound.
- **Modulation out**: published every sample of each tick (`ModOps::renderWindow`), so a route to a control another
  device reads per sample follows the petals' own edges:
  - Pinwheel 1, 2, 3: each spinner's petal window, 0 to 1 (1 while a petal acts), whichever rotor drives it.
  - Pinwheel Spin: the spin's angle, -1 to 1, a cycle a turn.
  - Pinwheel Speed: how fast the spin turns, 0 to 1 of Top.
  - On the card, one row of five chips: 1, 2, 3, Spin, Speed.
- **What only shapes the result**:
  - HP and Sub Thru, in one cell.
  - Mix, its name a Dub chip as on Wax.
  - Seed: the gusts' spread and the wind's turbulence.

The picture is an abstract line-art flower, face on, centred, no stem, drawn from the engine. Each spinner is a ring
of petals at its own radius, spinner 1 innermost, turning at its own rotor's real speed, each petal drawn by its outline
(`petalOutlineOf`, the very curve that cuts the sound) at its Width; a petal's outline brightens while it acts, and it
is filled the more solidly the heavier its rotor (by log Mass; a Free ring by its own effective Mass); a ring that is
off is a faint dotted circle. A Free ring carries a small tick on its rim for its own speed. The centre is the spin's
speed gauge: an arc, the needle its
speed, Top at the arc's end, the Governor's target a diamond, and with Steps the ladder's rungs as ticks, the held one
lit. Each ring is its Width's handle (a `ModHandle`, as Bubbles' Size is: dragged radially, outward wider; armable and
routable).

## Main usage story
1. Put Pinwheel on a pad, a vocal or a guitar, around half Mix.
2. Play: soft notes barely turn the pinwheel, and a loud phrase spins it up. The sound flutters faster the harder you
   play, and when you stop, the flutter slows through the tail. Set how heavy it is with **Mass** and how fast it
   coasts down with **Drag**.
3. Shape spinner 1's chop with **Petals**, **Width** (drag its ring) and **Edge**: one wide petal for a slow swell,
   eight narrow ones for a ticking shimmer.
4. Turn on spinner 2 with **Does** at Pan and a **Ratio** of 1/2 for a slow auto-pan under the chop, or spinner 3 on
   Repeat for a roll on every pass. Add **Doppler** for a rotary wobble.
5. On drums, turn on **Hits** and raise **Gust**: every hit shoves the rotor, so a busy fill spins it up and a
   breakdown lets it coast.
6. On a dubstep bass, spinner 1 on Gate with **Depth** full and **Edge** high (lotus petals) for stabs, or Filter with
   some **Reso** (EFFECTS) for the wub. Turn **Governor** to its top with **Steps** on: the bass chops on the grid, and playing harder (or a
   **Gust** on **Notes**) climbs it from eighths to sixteenths and lets it fall back. Set spinner 2 **Free** with a
   light **Mass** offset so it climbs first. Route **Pinwheel 1** to a second bass's volume or a reverb's send so
   they move in the same rhythm.
7. Turn **Top** up for an audio-rate buzz. With **Track** on, the buzz follows the note you play.
8. Press **Brake** for a stop on cue, and add **Air** for the breath of the petals.

## Design notes (engine)
- **A rotor is one equation.** Its speed s, in its Top's, follows ds/dt = (D - c s - (1 - c) s^2 - kStatic) / M: a
  linear and a quadratic drag (a full wind settles at Top for every Drag) and a Coulomb friction that stops it
  outright. Gusts are impulses of Gust x kGustKick / M; the Brake a fixed deceleration to a stop. The spin and
  each Free spinner's run the same law, each with its own Mass, Drag and Top.
- **Free offsets, 0.5 neutral**: Mass x 4^(2 (offset - 1/2)), Drag + (offset - 1/2) clamped, Top x 4^(2 (offset - 1/2)).
- **The governor** blends the free law with a pull toward its target speed over tau = Mass / 2, and adds a phase term,
  weighted Governor squared and critically damped against that pull, that puts each turn on the song position's grid
  lines, so a reload or a transport jump lands on the same chops. The song's beat is taken only while it plays.
- **Steps** quantises the target. The rung is chosen from the rotor's free equilibrium speed with hysteresis (left
  only once the free speed is two thirds of an octave from it), so a steady sound never flickers between rates. A Free
  spinner chooses its own.
- **A Geared ring's phase** is frac(Petals x Ratio x theta), theta the spin's turns kept modulo 12 (every Ratio times
  12 is whole), so it is continuous and exactly on the spin's grid. A Free ring's is frac(Petals x its own
  theta).
- **A petal's shape** over its pass is its outline across it: u = 1 - |phase - 1/2| / (Width / 2), and
  petalOutlineOf(u) = sin^2(pi u / 2) blended by Edge into the lotus, kLotusBow x (1 - (1 - u / kLotusBowWidth)^3) — the
  bow — plus the rest x a spire, 1 - (1 - u)^kLotusSpire (a 1/x-like approach to the point, its cusp softened over a
  tiny tau so its slope is finite), both steep parts floored at ~0.3 ms. Each Does is its own small processor fed the shape, Depth and its shared
  EFFECTS setting, inert at Depth 0 and at shape 0.
- **Top** is log2 turns a beat: the whole numbers -2 .. 3 are the grid (the value rounded onto them up to 1/32), and
  past it continuous, to 512 turns a beat.
- **Repeat** keeps a short line of the input per spinner (fixed, allocated with the device); on a petal's leading edge
  it marks where the slice starts, and while the petal covers it reads the slice from there, looping the shared Slice on
  the grid (never more than a quarter of its line), with a short crossfade at each loop.
- **Modulation out** is `kOutputs` with `ModOps` and `renderWindow`. Every rotor advances in the mod road's tick: the
  tick integrates the next 64 samples, and the sound reads the same samples back, so what is published is what acted
  on the sound. A gust heard in the sound reaches the rotors at their next computed sample, a tick later at most. On a
  host that does not tick, the sound advances them itself. One pinwheel per lane: no Poly.
- **Doppler** reads one delay line per ear, four-point Hermite past a sample and a straight line under one, so at no
  delay it is the sound itself, to the bit.
- **Silence is exact.** Air is at the sound's wind over -60 dBFS, never the breeze's; every Does is inert on silence
  (Repeat's slice is of the sound, and ends with it). So the output decays to exact zero while the rotors may still
  turn.
- **Not stored:** the rotors' speeds and angles, the state of the sound passing through, as an envelope follower's is.
  With the Governor at its top they are derived from the song position.
