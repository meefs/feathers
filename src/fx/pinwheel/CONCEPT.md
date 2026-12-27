# Pinwheel — concept

## Control concept
The player controls **a pinwheel their sound blows on**. The sound is the wind: the louder it plays, the harder it
blows, and the pinwheel turns. It has three rotors, each a ring of petals with weight. A rotor takes a while to get
going, keeps turning after the wind drops, and coasts to a stop when the wind is gone. Each petal that sweeps past
the sound sets off the effects routed to its rotor: Repeat catches a slice and rolls it, Crush lowers the bits, Filter
darkens, Gate cuts, Pan throws the sound from ear to ear. A quiet passage barely stirs the pinwheel; a loud one spins it
into a fast flutter; when the sound stops, the flutter slows through the tail. Spun fast enough, the petals become a
buzz with its own pitch.

It is also a chopper. With hard petals it gates a bass into stabs. With Steps, the wind spins a rotor up a ladder of
the song's grid rates: a turn every bar, half, quarter, eighth, sixteenth or thirty-second. Each chop lands on the
grid, so playing harder throws a wobble from eighths into sixteenths and back as it settles, the way a dubstep bass's
LFO jumps between rates. With **Drive** a rotor is motored to its Top whatever the wind does. That makes Pinwheel a
steady chopper on any sound, even a sustained or quiet one. Its turning is offered as modulation, sample by sample, so
other devices can follow the same rhythm.

**The rhythm rule.** Top, the Clock rate and the Steps ladder count turns of a rotor. A rotor chops Petals times a
turn. A rotor clutched fully to rotor 1 turns Ratio times for each of rotor 1's turns. Every rotor starts with four
petals and Top at 1/4, so out of the box the pinwheel chops sixteenths. There are no triplet rungs. Triplets come from
petals: 3 petals on a 1/4 turn give eighth triplets, and 6 give sixteenth triplets.

- **The wind** (what turns every rotor; the left side fader is Wind):
  - Wind: how hard the sound's loudness pushes.
  - Gust: how hard each light shoves the rotors. A light comes from Marble Run's feeds, each its own toggle:
    - Hits: every onset in the input.
    - Notes: every note played into the lane.
    - Clock: every Rate on the song's grid. With Poisson on, the lights land at random, Rate apart on average. This is
      the master strip's Clock, as on Wax. It does not need sound: each light shoves the rotors at its full Gust on
      silence too, so the petals turn, the picture moves and the outputs carry the motion with nothing coming in.
      Notes and Trig are the same; Hits and Wind follow the sound.
  - Trig: the house trigger, a gust on demand.
  - Retrig: a chip. While it is on, every note played into the lane snaps the rotors back to their start, so the
    pattern begins on the note: rotor 1 lands at Phase, a clutched rotor at Ratio x Phase, a free one at Phase. Separate
    from Trig, which stays a gust.
  - Retrig's Mode, a chip beside it printing Phase or Restart, greyed while Retrig is off. Phase (the default): only
    the angles snap, and the speeds carry on, so a spun-up pinwheel keeps its momentum through the note. Restart: the
    angles snap and every rotor stops dead, so each note winds the pattern up from rest over its Mass, the wind, Drive
    and the Governor. The Speed output reads the stop.
  - Phase (0 to 360 degrees): where a retrigger lands. Whether or not Retrig is on, it also turns the whole pattern by
    its value, so it is a modulatable offset too.
  - Breeze: a steady wind that keeps the rotors turning when the sound doesn't blow.
- **Brake**, the master button to the right of the picture: while it is held, every rotor brakes to a stop whatever
  the wind or Drive does.
  - Stop (Brake Time, under the Brake, modulatable): how hard it stops — the time a rotor of the default Mass takes
    from its Top to a standstill, from a near-instant 10 ms to a long 4 s wind-down. A heavier rotor takes a little
    longer: twice the time at four times the Mass. It reads in ms under a second, then in s.
- **Depth**, the right side fader: an overall depth that scales every effect's own Depth.
- **The rotors**, three, each its own group, each self-contained:
  - On: the rotor's name chip. While it is off, the rotor does nothing and costs nothing. Rotor 1 starts on; 2 and 3
    start off.
  - Rotor 1 is the master. It is always driven by the wind on its own law.
  - Clutch (rotors 2 and 3, 0–100%, modulatable): how firmly the rotor is coupled to rotor 1 at its Ratio.
    - At 100% (the default) it is locked rigidly to Ratio x rotor 1, phase-locked and on the grid with it.
    - At 0% it is disengaged: it runs on its own Mass, Drag, Top, Governor, Steps, Drive and the wind.
    - In between it slips. A heavy rotor on a light clutch lags and catches up slowly; a light rotor on a firm clutch
      follows closely. Only a nearly engaged clutch holds the beat; a partial clutch drifts around it.
  - Ratio (rotors 2 and 3): 1/4, 1/3, 1/2, 1, 2, 3 or 4 turns for each turn of rotor 1. It is stepped, so whole ratios
    stay on the grid. It greys at Clutch 0%.
  - The rotor's own law, which greys on rotors 2 and 3 at Clutch 100% (and on rotor 1 while nothing hears it: it is
    off, Doppler is at 0 and no rotor that is on is clutched to it):
    - Mass: how long it takes to spin up and coast down.
    - Drag: how fast the turning dies once the wind drops, and so how fast a given wind can spin it. It reads as the
      coast time from Top to a stop at this rotor's Mass.
    - Top, with Track under it: the fastest the rotor turns, as a grid value: a turn every 1/1, 1/2, 1/4, 1/8, 1/16
      or 1/32 of the song's grid. Past 1/32 it runs on into Hz, for an audio-rate buzz. With no tempo it reads in Hz.
      Track sets what Top follows: Off; Note, the note played into the lane; or Pitch, the pitch the crown's ear
      hears in the sound, so a rotor can follow a sung or played line. Middle C plays Top itself. Under Pitch, Top
      follows the pitch x the Crown's ratio (Top x pitch x Numerator / Denominator / middle C, at most 4 kHz), whether
      the Crown is on or not, so the ratio is lit while the Crown is on or a rotor that is on tracks Pitch. (Before 2026-12-26 Pitch ignored the
      Ratio. A patch with Track at Pitch and a Ratio other than 1 sounds different now. Nothing had shipped, so the
      keys are unchanged.)
      When Top moves (Track following a note or a pitch, or the tempo), the rotor's turns a second carry across, and
      it approaches its new speed over its Mass and Drag. Only Brake, Drag, static friction and the Governor slow a
      rotor; a note never does.
    - Drive, by Top: a chip. While it is on, the rotor is motored to its Top whatever the wind does. It still spins up
      and coasts over its Mass and Drag. Under Governor and Steps it holds Top's own rung, phase-locked to the grid.
      Brake still wins.
    - Governor·Steps: holds the rotor to a steady speed. At 0 the wind alone decides. As it rises, the speed is pulled
      towards a turn per Clock step. At its top the rotor is locked to the grid, each turn landing on a line, and the
      wind only chooses the rung (with Steps) and blows the Air. Steps is the Governor's name chip, reading Governor
      and, when pressed, Steps (as Mix's reads Dub). With Steps on, the target is no longer the one Clock rate but the
      grid rung nearest the speed the wind would spin the rotor to, up to Top. A rotor climbs from rung to rung over
      its Mass, so a heavy one slides between rates and a light one snaps. Each rotor has its own Governor and takes
      its own rung; on a clutched rotor their effect fades as the clutch engages, and at 100% only rotor 1's grid
      matters.
  - Petals: 1 to 8, round the ring; 4 to start. For triplets, use 3 or 6.
  - Width: how much of each petal's share of the ring it covers. Its handle is on the picture: drag the ring outward
    for wider.
  - Spread: the petals across the ears, a pill on the rotor's caption line. The right ear meets each petal Spread x a
    petal later in the turn: at 0 both ears alike, as before; at 50% the right ear's petals fall between the left's, so
    the chops alternate; at 100% it is the same pattern a whole petal on.
  - Edge: the petal's outline, and the chop is its shape. The picture draws it and the sound is cut by it, through one
    function. At the bottom the petal is round, a smooth swell. At 60% it is a lotus, an ogee: sides that bow out
    low on the petal, then curve in to meet at a sharp point. The bow rises steeply off the side, a hard chop, so stabs
    stay stabs. At the top it is a square, a hard gate: the sides rise straight up and the top is flat across the
    petal. From the lotus to the square the point flattens out as the sides go upright. Every steep part lasts at
    least about 0.3 ms, so neither the point nor the square's sides click.
  - Symmetry: a house mode cell with five zones (Width, Edge, Phase, Asym, Twist), each with its own unbounded
    coordinate. At 0 every petal is identical, symmetric and evenly spaced, exactly. Moving the coordinate varies the
    petals one from another on phi triangles, as Murmuration's Motion and Disperser's Twist do. Width varies their
    widths, Edge their outlines, Phase their spacing, and Asym how they lean: one side steeper, the other longer, so
    the chop's attack and release differ. Asym leans the whole ring one way together. Turned up from 0, every petal
    swells and cuts off; turned down, every petal gets a sharp attack and a slow release (a plucked chop). Each petal's lean differs a little from the ring's (within 30%), but none cancels. Twist moves all four at
    once at incommensurate rates, its lean by the same law. The sound and the picture use
    the same per-petal values.
- **The effects**, a column left of the picture, one of each, acting in this order:
  - Repeat (Depth, Slice, Decay, Pitch, Rev, Stutter): each petal catches a slice of the sound as it arrives and rolls it while
    it covers, a stutter on every pass. Slice is on the grid: 1/64, 1/32, 1/16, 1/8 or 1/4. Depth is its share against
    the live sound. Because it comes first, it catches the clean sound. Decay makes each repeat quieter than the one
    before. Pitch transposes the repeats by varispeed, up to an octave either way (up is faster). Rev plays them
    backwards. Stutter makes each repeat shorter than the one before, so the roll ratchets faster through the petal.
    The first pass is always the live sound.
  - Crush (Depth, Bits/Rate, Jitter, Tone, Fold, Mix): fewer bits (whole ones) and a lower rate. Bits alone at the bottom, rate
    alone at the top, both at a half. Jitter wobbles the lower rate, each held sample up to half again longer or
    shorter, from the Seed. Tone is a lowpass after the crush to soften its edge, open at the top. Fold drives
    the sound up and folds it back on itself before the bits, a bright hollow edge. Mix sets the crushed sound against
    the clean one under each petal, all crushed at the top.
  - Filter (Type, Cutoff, Reso, Depth, Drive, Key, Slope): the synth's filter. Type is Off, LP, BP or HP; Off
    (the default) is the sound itself, bit for bit, and costs nothing. Any other Type filters all the time at Cutoff (Hz, 20 Hz to 18 kHz),
    petals or not: LP at 20 Hz is near silence. Depth is bipolar, in octaves (up to six either way): a routed petal
    moves the cutoff from Cutoff by Depth x shape octaves, up to open it (the classic wub from a low Cutoff), down to
    close it. With no routed rotor that is on, it is a static filter. The overall Depth fader scales the movement, not
    the static filter.
    - Drive saturates the sound into the filter: grit under the wub.
    - Key: Cutoff follows the note played into the lane; middle C plays Cutoff itself.
    - Slope: 12 dB an octave, or 24 (two stages).
  - Gate (Depth, Inv, Smooth, Duck, Hold, Shape): the level dips by Depth, shown in dB; at full Depth it cuts to silence. Inv opens
    the sound under each petal and cuts it between them. Smooth adds an attack and release of up to 20 ms beyond what
    Edge gives. Duck makes the dip follow the sound's level: the louder, the deeper. Hold keeps each dip at its deepest
    for up to 100 ms more before it lifts. Shape bends the dip's curve: up a fuller cut (deep sooner), down a narrower
    one, only the petal's peak.
  - Pan (Depth, Spread, Width, Mode, Haas): under Mode Flip, the sound is thrown across the field as far as Spread, at
    equal power, and back, the other way on each pass. Under Mode Sweep it is carried across the field as each petal
    passes, from the left at the petal's leading side to the right at its trailing side. Under Mode Orbit it goes round
    your head once a petal pass, the far ear later and duller, as a head hears it (Windmill's Circle, brought back);
    Spread sets how far round, a whole circle at the top. Width narrows the stereo image
    as each petal covers, to mono at the top. Haas delays the far ear by up to 20 ms under each petal, for width
    without a change of level.
  - Every further setting starts where it changes nothing (Decay 0, Pitch 0, Rev off, Stutter 0, Jitter 0, Tone open,
    Fold 0, Mix full, Drive 0, Key off, Slope 12 dB, Inv off, Smooth off, Duck 0, Hold off, Shape 0, Width 0,
    Mode Flip, Haas off), so an effect sounds as it did until one is moved.
  - Three routing chips per effect, R1 red, R2 orange, R3 green, choose which rotors drive it. To start, rotor 1 drives
    Gate alone. An effect acts by the largest window of its routed rotors.
  - An effect with no routed rotor that is on, or at Depth 0, is inert and costs nothing. Its knobs grey while no
    routed rotor is on: the chips and the On chips on the same face wake them. The Filter is the exception: it is a
    static filter whenever its Type is on, so its Cutoff, Reso, Drive and Key grey only at Off, and its Depth while no
    routed rotor is on.
- **Around you**:
  - Doppler: how far the tips bend the pitch as they come and go, following rotor 1's turn.
- **The pinwheel's own sound**:
  - Air: a breath of noise on each petal's leading edge, on every rotor that is on. It is as loud as the sound's wind;
    a breeze alone makes none, so the rotors fall silent with the sound.
- **The Crown** (violet, under the Brake): an audio-rate centre spinner at the pitch heard in the sound x its ratio.
  - On: its chip. Off, it does nothing, and the ear does not listen unless a rotor tracks Pitch.
  - Ratio, "n : d" in one cell as FM Source's: a Numerator and a Denominator, each a whole number 1 to 32 (FM's own
    range), and the crown turns n times for every d cycles of the pitch. 1 : 1 is the note itself, 2 : 1 an octave up,
    3 : 2 a fifth up, 1 : 2 an octave down. Both modulatable, in whole steps. It replaced a seven-entry Ratio menu
    (1/4 to 4) on 2026-12-26; that key is retired, and an old patch loads with the crown at 1 : 1 (a retired key
    carries into one successor only, and nothing had shipped).
  - Glide, a pill: how the heard pitch moves to a new note, from off (the bottom, which reads "off": at once, as
    before) to 4 s. The crown and every rotor tracking Pitch read the glided pitch, so they slide between notes; the
    note readout above shows the pitch the ear hears. Lit by the ratio's rule.
  - Depth: how deep it rings the sound, a note-locked shimmer, 70% to start. From 0 (none) through a full tremolo at
    the pitch at 50% to a true ring modulation at 100%, where the note itself is gone and only its sidebands are left.
    The ratio greys while it is off and no rotor that is on tracks Pitch; Depth greys while it is off.
  - The ear is a pitch follower on the input, from 30 Hz (a dubstep sub) to 1 kHz, with a confidence that is soft
    rather than a gate, so a driven bass or a chord still rings. When the pitch stops being clear, the crown keeps
    ringing at the last clear pitch for 300 ms (its Hold) and then fades; the pitch holds where it last was clear.
  - The block shows what the ear hears: the pitch as a note and cents ("A2 +3¢"), and a bar as long as it is sure.
- **Modulation out**: published every sample of each tick (`ModOps::renderWindow`), so a route to a control another
  device reads per sample follows the petals' own edges:
  - Rotor 1, 2, 3: each rotor's petal window, 0 to 1 (1 while a petal acts), in the rotors' colours.
  - Crown: the crown ring's window, 0 to 1, in violet.
  - The window carries the same chips as the card, in their colours, in the master strip's OUTPUTS block: press one
    to arm it and drag onto a control to route it, so the routing workflow can be done entirely from the window.
  - Spin: rotor 1's angle, -1 to 1, a cycle a turn.
  - Speed: how fast rotor 1 turns, 0 to 1 of Top.
- **Post FX** (SKLITTER's): a lane of devices on Pinwheel's whole output, after its Mix, on the window's right edge (a
  rail collapsed to a strip to start, opened to a lane column). Putting devices after Pinwheel in the lane would sound
  the same; the point is that a whole Pinwheel patch, with what follows it, is saved as one preset. Empty (or never
  opened), it costs nothing. A device in the lane can be modulated by the pinwheel it sits in: the rail offers the
  six outputs (Rotor 1, 2, 3, Crown, Spin, Speed) as sources there, so a reverb's send can open with each petal.
- **Active/Off** (the head chip, on the card and the window): Off, Pinwheel passes the sound itself, after a short
  fade so it never clicks, while the Post-FX lane keeps running on it, so a reverb's tail there survives.
- **The card** shows the flower and one rotor's controls at a time. Three rotor tabs, 1, 2 and 3, sit beside its Edge
  pill, each with a bar in its rotor's colour that dims while that rotor is off. A tab picks whose Top, Drive, Governor
  (and Steps), On, Petals, Symmetry and Edge the card shows, and a click on a ring of the flower picks its tab too, as does grabbing the ring's width handle (the same press
  still drags the width).
  Each tab's controls are that rotor's own, so they drive, are modulated and grey as that rotor. The tab is a view, not
  the sound: it is stored nowhere. Rotors 2 and 3's Clutch and Ratio are the window's: on the card they would cost the
  flower its size.
- **What only shapes the result**:
  - HP and Sub Thru, in one cell.
  - Mix, its name a Dub chip as on Wax.
  - Seed: the gusts' spread and the wind's turbulence.

The picture is an abstract line-art flower, face on, centred, with no stem, drawn from the engine. Each rotor is a ring
of petals at its own radius, rotor 1 innermost, turning at its own real speed. Each petal is drawn by its outline
(`petalOutlineOf`, the very curve that cuts the sound) at its own centre, width, edge and lean from Symmetry. Its
points are packed tighter toward the corners, so a square petal's upright sides are drawn upright. A petal's outline
is a stroke whose weight is its rotor's Mass: a band between two copies of the outline offset in width, tapering to
1 px at the tip and at both base corners. The taper follows the position across the petal, so on a square petal it
is 1 px up the sides and at the top corners, and heaviest across the middle of the top. It brightens while it acts. A ring that is off is a faint dotted circle. A ring with a Spread draws its right ear's petals too: each again Spread x a petal back, the same weight and brightness as the left's, in the rotor's colour turned 18° round the hue wheel, so the two ears are told apart without leaving the rotor's colour.
The crown is a fine violet fringe of many thin petals in a band of its own round the centre gauge, inside rotor 1's
ring. It is drawn whenever the crown is on: faint while nothing is heard, so you can see where it is, brightening as the
ear grows sure (after its Hold), and as dense as the pitch heard is high. It is hidden only when the crown is off.
Faint in the background round the flower's edge, the fifty letters of the Sanskrit alphabet (sixteen vowels and
thirty-four consonants; not Om) fade in with the ear's confidence, after its Hold. The letter at the heard pitch
class's place round the ring (C at the top, a semitone a twelfth of the way round, clockwise) glows a little more, so
the ring shimmers as the pitch moves. They are hidden while the crown is off. They are drawn in a subset of Noto Sans
Devanagari (SIL OFL 1.1) the editor embeds.
Behind the petals, faint, a scope draws each rotor's window over the last bar in its colour (from the readings: a
fixed, peak-decimated history); a rotor that is off draws no trace. The centre is rotor 1's speed gauge: an arc, the
needle its speed, Top at the arc's end, the Governor's target a diamond, and with Steps the ladder's rungs as ticks,
the held one lit. Each ring is its Width's handle (a `ModHandle`, as Bubbles' Size is: dragged radially, outward wider;
armable and routable).

## Main usage story
1. Put Pinwheel on a pad, a vocal or a guitar, around half Mix.
2. Play: soft notes barely turn the pinwheel, and a loud phrase spins it up. The sound flutters faster the harder you
   play, and when you stop, the flutter slows through the tail. Set how heavy rotor 1 is with **Mass** and how fast it
   coasts down with **Drag**.
3. Shape rotor 1's chop with **Petals**, **Width** (drag its ring) and **Edge**: one wide petal for a slow swell,
   eight narrow ones for a ticking shimmer. For triplets, use 3 or 6 petals. Move **Symmetry** for petals that differ.
4. Turn on rotor 2, route **Pan** to it, and set a **Ratio** of 1/2 for a slow auto-pan under the chop. Or turn on
   rotor 3 for **Repeat**, a roll on every pass. Add **Doppler** for a rotary wobble.
5. On drums, turn on **Hits** and raise **Gust**: every hit shoves the rotors, so a busy fill spins them up and a
   breakdown lets them coast.
6. On a dubstep bass, set **Gate** with Depth full and **Edge** at 60% (lotus petals) for stabs, or at the top for a
   square gate, or route **Filter** with some **Reso** for the wub. Turn **Governor** to its top with **Steps** on: the bass chops on the grid, and
   playing harder (or a **Gust** on **Notes**) climbs it from eighths to sixteenths and lets it fall back. Pull rotor
   2's **Clutch** down and give it a light **Mass**, so it climbs first. Route **Rotor 1** to a second bass's volume
   or a reverb's send so they move in the same rhythm.
7. For a steady chop on any sound, even a sustained or quiet one, turn on **Drive**: the rotor is motored to its Top,
   and with Governor and Steps it holds Top's rung on the grid. Low **Mass** and high **Drag** make a rotor close to an
   LFO whose rate follows your playing; with Drive, a plain LFO at Top, synced under Steps.
8. Turn **Top** up for an audio-rate buzz. With **Track** at Note, the buzz follows the note you play; at Pitch, the
   pitch you sing or play into it. Turn on the **Crown** for a shimmer locked to the note itself.
9. Press **Brake** for a stop on cue — **Stop** short for a dead halt, long for a tape-stop wind-down — and add
   **Air** for the breath of the petals.

## Design notes (engine)
- **A rotor is one equation.** Its speed s, in units of its Top, follows ds/dt = (D - c s - (1 - c) s^2 - kStatic) / M:
  a linear and a quadratic drag (a full wind settles at Top for every Drag) and a Coulomb friction that stops it
  outright. Gusts are impulses of Gust x kGustKick / M; the Brake is a torque that clamps
  harder on a heavier rotor, as the square root of its Mass: ds/dt = -sqrt(M0 / M) / T, constant to the stop, T the
  Brake Time and M0 the default Mass (0.5 s). So a rotor at speed s stops in s x T x sqrt(M / M0): from Top at the
  default Mass, exactly T.
  Drive sets the push to at least a full wind, 1 + kStatic, so it settles at Top. Every rotor runs the same law with
  its own Mass, Drag and Top. Drag's readout is coastSecondsOf(M, c), the law integrated from Top to rest.
- **The clutch** (rotors 2 and 3, c its amount) mixes the rotor's own step with a pull toward Ratio x rotor 1:
  ds = (1 - c) x own + c x (target' - s) / (kClutchTau x M) dt, where own is the rotor's own law for the sample (wind,
  gust, governor, Drive, Brake) and the target is Ratio x rotor 1's turn rate over this rotor's Top. Target' adds a
  phase pull, the turn's error over kClutchPhaseSeconds, weighted ((c - kClutchPhaseFrom) / (1 - kClutchPhaseFrom))^2
  from kClutchPhaseFrom = 0.8 up, so below it a clutched rotor slips freely around the beat. At exactly 1 the rotor is
  rigid: theta = Ratio x rotor 1's theta, modulo 12 (every Ratio times 12 is whole), so it is continuous and exactly
  on the grid. At exactly 0 the pull is skipped and the rotor is its own law, to the bit.
- **The governor** blends the free law with a pull toward its target speed over tau = Mass / 2, and adds a phase term,
  weighted Governor squared and critically damped against that pull, that puts each turn on the song position's grid
  lines, so a reload or a transport jump lands on the same chops. The song's beat is taken only while it plays.
- **Steps** quantises the target. The rung is chosen from the rotor's free equilibrium speed with hysteresis (left only
  once the free speed is two thirds of an octave from it), so a steady sound never flickers between rates. Each rotor
  with its own law chooses its own.
- **A petal's shape** over its pass is its outline across it: u = 1 - d / (w / 2), d the turn's distance from the
  petal's centre in petal shares. petalOutlineOf(u) has three shapes:
  - the round, sin^2(pi u / 2);
  - the lotus, kLotusBow x (1 - (1 - u / kLotusBowWidth)^3) (the bow) plus the rest x a spire,
    1 - ((1 - u + tau)^m - tau^m) / ((1 + tau)^m - tau^m), with m = kLotusSpire and tau the tip's rounding;
  - the square, min(1, u / w), with w = max(1e-3, the floor).
  Edge blends them in two linear halves: round to lotus by Edge / 0.6 over 0 .. 0.6, so 0.6 is exactly what Edge 1
  was before, then lotus to square by (Edge - 0.6) / 0.4 over 0.6 .. 1. Each half moves every point of the outline
  one way (the square holds the lotus, so the second half only widens). Every steep part, the square's sides among
  them, is floored at about 0.3 ms. A rotor's window is the largest over its petals. Edge is stored under the key
  `pinwheel_rN_outline`; the old `pinwheel_rN_edge`, on the old scale, is dropped, since nothing has shipped.
- **Symmetry** gives each zone's amount as fade x (0.4 + 0.6 x tri(coord x rate + offset)), fading in over the first
  half unit and exactly 0 at 0. Width, Edge and Phase use rate phi^-1/2; Twist uses phi^1/2, phi and phi^3/2 for
  width, edge and phase. The lean is signed instead, `leanOf(c, rate)`, with rate phi^-1/2 for Asym and phi^2 for
  Twist. Over the first unit it is c itself, so it runs 0 to full and takes the coordinate's sign. Past that it is
  sign(c) x (1 - 2 tri((|c| - 1) rate / 2)) x (0.6 + 0.4 (1 - tri((|c| - 1) rate phi))), which is continuous at the
  unit and wanders both the amount and the sign. Petal j takes the triangle tri((j + 1) / phi^p) (p = 1 width, 3 edge, 4
  phase, 5 asym — since phi^-n is an integer plus F(n) phi, these are tri(F(n) (j + 1) phi) for F = 1, 2, 3, 5, four
  distinct sequences; not 2, whose triangles are 1's, since 1 / phi^2 = 1 - 1 / phi): its centre
  (j + 1/2 + 0.8 phase (t - 1/2)) / P, its width w (1 + 0.8 width (2t - 1)), its edge E + edge (t - 1/2), and its skew
  k = 0.95 lean (1 + 0.3 (2t - 1)) / max over the ring's petals of (1 + 0.3 (2t - 1)). Every petal has the lean's sign
  and lies within 30% of it, and the most-leaning petal sits at exactly 0.95 x |lean| of its half-width.
- **Asym's lean** maps x across the petal (-1 the side the reader meets first, 1 the other) onto the symmetric
  outline's 0..1 with the peak moved to x = k: [-1, k] onto its rise, [k, 1] onto its fall, u = (x + 1) / (k + 1) or
  (1 - x) / (1 - k). The petal's width is unchanged; its sides take (1 + k) and (1 - k) of it, each side's steep part
  floored at its own share. At k = 0 it is the symmetric outline, to the bit (`skewedAcrossOf`).
- **Retrig and Phase.** A rotor's effective angle is its turns plus an offset: Phase for rotor 1 and a free rotor,
  Ratio x Phase for a clutched one. A retrigger (a note, Retrig on) lands on the rotors' next computed sample, as a
  Notes gust does. It sets rotor 1's turns and every unlocked rotor's to 0; a locked rotor follows rotor 1. Under
  Restart it sets every speed to exactly 0 on that sample as well (the locked rotor's following rotor 1's), and each
  free rotor then steps its own law from rest. A gust that came with the note (the Notes feed) waits one sample, so it
  lands on the first sample from rest instead of being lost to the stop. The jump is crossfaded over 3 ms: the old
  pattern runs on beneath the new and fades out, at the rate it had (under Restart too, so the stop belongs to the new
  pattern only), in the windows (and so in every effect, Repeat's slices included) and in Spin, so no edge steps. The
  stop itself adds no step: a gated output's largest step through a Restart equals the Phase snap's. The governor still pulls the turns back to
  the song's grid over its time. Doppler's delay follows the new angle at once.
- **The crown's ear** is the YIN difference function over a copy of the sound lowpassed and decimated to about
  12 kHz. Every 256 decimated samples, over the last 768 (two periods of 30 Hz), it takes d'(tau), the
  cumulative-mean-normalised difference, for tau from rate / 1 kHz to a tenth past rate / 30 Hz. The first dip under
  0.35, followed to its minimum and refined by a parabola, is the period. Its confidence is soft: smoothstep from
  d' = 0.45 (none; white noise's deepest dip is about 0.5) to d' = 0.1 (full), from that dip (and 0 while the sound is
  under -80 dBFS RMS). A Hold keeps the confidence a clear pitch reached for 300 ms after it falls, then lets it follow,
  smoothed over 30 ms. All of it is in fixed arrays.
- **The Glide** is a one-pole on log2 of the ear's pitch (the house's glide, as Pond's Size), its time constant the
  Glide's value: each sample log2 f += (log2 heard - log2 f) x (1 - exp(-1 / (T x rate))). The first pitch heard lands
  at once; nothing changes while nothing is heard; off, the ear's pitch is read directly, bit for bit, and nothing is
  kept, so turning it on starts at the pitch heard then. The crown steps it each sample; a rotor's law reads it as
  each block of the rotors' ring begins, as it reads the ear.
- **The crown** turns at min(pitch x n / d, 0.45 x the rate), ahead in the rotors' ring. Near Nyquist it fades to the
  dry sound instead of aliasing: the ring's e and the Crown output are scaled by a fade that is 1 below 0.40 x the rate
  and 0 at 0.45 x it and above (a smoothstep between, on pitch x n / d), followed by a 5 ms one-pole so a pitch that
  crosses the band does not step it, and landed exactly on 0 or 1 once within 1e-7 of it. Under the band it is exactly
  1, so a crown there is what it was. It is held while nothing is heard. The crown runs ahead in the rotors' ring, so its
  published window is the one that cut the sound. Its window (the Crown output) is confidence x fade x
  (1 - cos 2 pi turn) / 2. It acts after the five
  effects by one law from none through AM to a ring: with e = Crown Depth x overall x confidence x fade, the sound x
  ((1 - e) + e cos 2 pi turn). That is the sound itself at e = 0, a full AM ((1 + cos) / 2, silent once a cycle) at a
  half, and a ring modulation (x cos, the carrier gone) at 1, linear between. The overall Depth is 1 at its default, so
  it does not shrink the crown. It is self-contained (`crownGainOf`), so its effect can change on its own.
- **The effects' further settings**, each neutral at its default:
  - Repeat: repeat k is (1 - Decay)^k as loud. With Pitch p or Rev, each loop reads the slice at 2^(p / 12) samples a
    sample, linearly interpolated (backwards with Rev), lasting slice / rate, and fades in and out over the seam.
    Stutter s: repeat k reads only the slice's first S_k = max(min(S, 2 seams), round(S (1 - s / 2)^k)) samples (and
    lasts S_k / rate); the live pass is the whole slice.
  - Crush: each hold is the rate's x (1 + Jitter / 2 x (2r - 1)), r from the Seed's stream. Tone is a one-pole at
    18 kHz x 2^(-8 (1 - Tone)) on the crushed sound, bypassed at the top. Fold f: before the bits the sound is
    foldOf((1 + 4 f a) x), a = Depth x window, foldOf the triangle fold (the identity inside +-1, each overshoot
    reflected back). Mix m: the output is clean + m (crushed - clean).
  - Filter: Drive feeds the filter tanh(g x) / g (g = 1 + 9 Drive, unity for small signals). Key is
    Cutoff x 2^((note - 60) / 12) once a note is played (Key is a note listener, as the Notes feed and Track are).
    Slope 24: two stages of the Type in series at the same frequency, the first at Butterworth damping (k = sqrt 2),
    Reso on the second. (The Filter once had an Env, Cutoff following the sound's level; it is gone, and its key,
    `pinwheel_filter_env`, is retired: a patch holding it loads, the value dropped with its reason.)
  - Gate: the drive is the window through a one-pole of Smooth x 20 ms, 1 minus it with Inv, and the depth is
    Depth x (1 - Duck + Duck x the sound's wind). Shape c raises the drive to 2^(-2c) first. Hold h then keeps the
    drive at its deepest for h x 100 ms once it begins to lift, and lets it go no faster than a whole dip in 0.3 ms.
  - Pan: the side is narrowed by Width x Depth x window before the throw. A Flip throw is +-Depth x Spread x window,
    its sign flipped on each leading edge. A Sweep throw is Depth x Spread x (2a - 1) x sqrt(window), where a is the
    position across the petal giving the window: 0 at its leading side, 1/2 at its centre, 1 at its trailing side
    (`ringReadOf`, which also gives the window, so the two never disagree). The rotors pass a beside each window.
    An Orbit throws nothing. Its side is Depth x sqrt(window) x sin(Spread x 2 pi x (a - 1/2)), -1 left .. 1 right
    (`orbitSideOf`: at full Spread, left a quarter across, right at three quarters, in front at the centre, 0 between
    petals). After the effects, on the line Doppler reads, the far ear (away from the side) is read
    0.66 ms x |side| late, interpolated, so it moves without a zipper. Doppler's delay is on both ears, so on the far
    ear the two add, as Windmill's Circle and Doppler did. That ear is then 1 - 0.5 |side| as loud and 0.8 |side| of
    the way into a one-pole at 2.5 kHz (the head's shadow). A centred source, or a Pan that does not run, places
    nothing: the line is not read for it, so Depth 0 is the sound itself, bit for bit.
    Haas h: the far ear (away from a Flip throw; past the middle of a Sweep or an Orbit, the left) is crossfaded toward
    its own sound h x 20 ms earlier, by Depth x window (x |2a - 1| in a Sweep or an Orbit). The delay glides to the knob
    over 50 ms, from a fixed line allocated with the device. Width and Haas act under all three modes.
- **The Filter** is a state-variable filter (Reso its Q) at hz = clamp(Cutoff x 2^(Depth x overall x shape), 20 Hz,
  0.45 x the rate). LP and HP are the filter alone, BP its band (unity at the centre). Off returns before any work. It is
  live whenever its Type is on, unlike the other effects, which wait for a routed rotor that is on.
- **The effects** run in order (Repeat, Crush, Filter, Gate, Pan), each driven by the largest window of its routed
  rotors that are on, at its own Depth x the overall Depth. An effect with none, or at Depth 0, is skipped entirely.
  Each is its own small processor, inert at shape 0.
- **Top** is log2 turns a beat: the whole numbers -2 .. 3 are the grid (the value rounded onto them up to 1/32), and
  past it continuous, to 512 turns a beat.
- **Repeat** keeps a short line of the input (fixed, allocated with the device). On a petal's leading edge it marks
  where the slice starts, and while the petal covers it reads the slice from there, looping Slice on the grid (never
  more than a quarter of its line), with a short crossfade at each loop. It catches afresh after half its line, so a
  stopped rotor never loops one slice for ever.
- **Modulation out** is `kOutputs` with `ModOps` and `renderWindow`. Every rotor advances in the mod road's tick: the
  tick integrates the next 64 samples, and the sound reads the same samples back, so what is published is what acted
  on the sound. A gust heard in the sound reaches the rotors at their next computed sample, a tick later at most. On a
  host that does not tick, the sound advances them itself. One pinwheel per lane: no Poly.
- **The scope** is each rotor's window, peak-decimated over kScopeBeats / kScopePoints of a beat, published oldest
  first in the readings, kScopePoints a rotor.
- **Doppler** reads one delay line per ear, four-point Hermite past a sample and a straight line under one, so at no
  delay it is the sound itself, to the bit.
- **Silence is exact.** Air follows the sound's wind over -60 dBFS, never the breeze's; every effect is inert on
  silence (Repeat's slice is of the sound, and ends with it). So the output decays to exact zero while the rotors may
  still turn.
- **Awake while something can turn the rotors** (`canTurn`): a rotor still coasting, the Clock on with Gust up, a
  Breeze past the static friction, or a rotor's Drive or Governor. While any can, `holdsTail` answers yes on silence,
  so the rotors, the picture and the outputs keep moving while the sound stays exactly 0. Once none can and the
  rotors have stopped (friction brings them to exactly 0), it rests as before, with no timeout. Off, nothing turns.
- **Spread** gives each rotor two windows. The right ear's is the same ring read at its turn + Spread / Petals of a turn
  (its own Petals, its own Symmetry by petal index, the same retrigger crossfade), and it equals the left's at Spread 0.
  Repeat, Crush, Filter and Gate act on each ear by that ear's window (the largest of its routed rotors'), each ear with
  its own state: Repeat's slice, Crush's hold and Jitter stream (seeded alike), the Filter's frequency, the Gate's Smooth
  and Hold. Ears under the same petal step alike, so Spread 0 is the old sound to the bit. Pan is one movement of both
  ears, so it keeps the left ear's window and position. Each rotor output is an ear pair while its Spread is not 0
  (`pairWhile`): the right ear's value and per-sample window are its right-ear window, and a mono reader keeps the
  left. The Post-FX lane's sources stay mono: a core source is one cell, so a lane pair would need paired macros in the
  rack.
- **The Post-FX lane** is a `rack::LazyLane` (COMP's and the Delay's component) held by the device's ops
  (`pinwheel_ops.cpp`, above the rack, in `feathers-fx-sklitter`): built only when asked for, run on the output after
  the mix (the mono road as a pair, its left the stereo road's), its devices' latency the device's, its tail keeping the
  device awake, and its body saved under the stable lane id 0.
- **The lane's core sources** are Pinwheel's six outputs in their order, each with the outer output's polarity (Spin
  -1..1, the rest 0..1), and each READ PER SAMPLE. Both are declared on every lane the device builds, before the audio
  thread sees it (`setCoreBipolar`, `setCoreWindowed`). Before each lane tick the ops publish every output's 64 values
  (`publishCoreSourceWindow`): the very curve `renderWindow` gives the outer graph, from the same look-ahead. Their
  end is also the cell, so a block-rate reader agrees with it. A windowed control in the lane, such as a Bus Utility's
  gain, then follows a petal sample by sample, as it would on the outer graph.
  - The lane's tick is put on the holder's, the host's tick phase where it says one.
  - A host that cuts its blocks on the tick hands every call inside one tick, so nothing is cut, and `tick` has
    already computed the look-ahead, so the sound is untouched.
  - Without one, a block is cut only where a lane tick begins: the windows are read from the look-ahead before the
    engine consumes it. A piece that starts mid-tick re-publishes from its phase.
  - Off, the six lie flat at 0, the rest the rack publishes for a switched-off output, so the lane and the outer graph
    agree.
  The routes are the lane's own, saved in its body.
- **Enabled** is honoured by the device itself, because the rack calls its audio whatever Enabled says (the Post-FX
  lane must keep running). Off, the output crossfades to the input over 5 ms (out = chop + b (in - chop), b rising
  1/240 a sample at 48 kHz). Once b reaches 1 the device does no work and leaves the buffer as it came, bit for bit:
  the rotors hold where they are, `holdsTail` answers no (the lane answers for itself), and the rack rests the
  outputs. On again, b falls back over the same 5 ms. A device loaded Off starts at b = 1.
- **Not stored:** the rotors' speeds and angles, like the state of an envelope follower. With the Governor at its top
  they are derived from the song position.
