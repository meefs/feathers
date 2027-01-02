# FM source (the Oscillator): concept

## Control concept

The FM source is one voice's sound-maker inside an FM lane. A lane holds one source, and the lane's
sources can modulate each other (the rack's routing), so a source is both something you hear and
something that bends its neighbours.

- **What it is:** a pitched oscillator whose *kind* says where its sound comes from: Basic Shapes
  (a mix of sine, triangle, saw and square), Noise, Sub, Wavetable, or Sample (a file).
- **What sets its pitch:** the note, shifted by the pitch cells (Octave, Semitones, the harmonic
  ratio, Coarse, Fine). A Sample adds its own play style: Keyed (the note sets the pitch, by as much
  as Key Follow says), Fixed (the note is ignored, the pitch cells still apply), Raw (no pitch at all, and one part).
- **What bends it:** the phase warps under the controls, the stack's detune and spread, and anything
  routed in. The warps shape the cycle; the stack makes copies of it (a Sample's copies each read the
  file from the play point, at their own detuned speeds, in Keyed and Fixed); routes move any
  modulatable control.
- **What only shapes the result:** Level (and its ears), the start phase, and, for a Sample, its
  region (Start, End, loop points, fades, speed, reverse).
- **A Sample can hold layers:** any number of files, in order, each with its own trim, tune, level, speed,
  direction, fades and, if it wants one, loop. A layer's settings are its own and are not modulated; the
  controls on the card apply on top of every layer (its Start and End are shares of the layer's part of
  the file), so moving or modulating one moves them all. No layer is special, and a Sample with one
  untouched layer is a plain sample.
- **Layer picks which one a note plays:** its travel is shared out evenly among the layers, and a note
  takes its layer as it starts and keeps it, so a modulated Layer gives each new note its own. It appears
  from two layers up; the plot and the file's name show the layer it is set to, and a load replaces that one.
- **The file's name over the plot becomes the list of layers** from two up: an arrow either side, and the list
  itself. It picks which layer is *shown* (and loaded into), never what plays; moving Layer brings the plot
  back to where Layer stands. The list's foot moves the shown layer up or down, or removes it.
- **Or Layer crossfades through them** (the switch under the knob: Switch or Crossfade): it stands on a layer or
  between two, at equal power, and moves while notes sound. Every layer keeps time from the start of the
  note, so one faded in late is where it would have been. Two are read at a time, whatever the number, and
  the plot shows the louder. A note keeps the mode it started in.
- **The window has two views of a layered sample: All layers and Edit layers.** All layers is the card's controls,
  which apply on top of every layer. Edit layers is the settings of the one in the list, on a plot of its own: the
  trim, fades and loop as handles, and under it Level, Semi, Cents, Speed, Reverse and Loop ("Card" follows the
  card's). A layer's fade is a length of its own, and the card's is added to it. Nothing there is modulated, and
  each gesture is one undo step. Layers are always one list, never a tab each: there can be any number.
- **A file held over a sample offers two places, Replace and New layer**, on the plot, the folded card's
  picture and a Rack pad that has a sampler. Replace takes the layer Layer is set to; New layer adds one at
  the end, with settings of its own. Several files at once are always layers. Adding is one undo step.
- **The hero:** the picture of what the kind plays: the wave mix, the table's surface, or the file's
  waveform with its markers. Controls sit on or under it.

## Main usage story

1. Add an oscillator to a lane (it makes sound as soon as it is on).
2. Pick its kind (the add menu's "Sampler" is this Oscillator already set to Sample). For a sample, drop a file on the plot or press Load; drop more to layer them.
3. Set the part of the file that plays (Start, End: a handle cannot be dragged past the other) and, if wanted, a loop; hear it at the played key. A struck key starts the file again from Start, a re-strike on a voice still ringing included.
4. Choose how the key treats it: keep it keyed, play every key at one pitch (Fixed), or play the file
   as it is (Raw), then tune it with the pitch cells where they apply.
5. Shape it: a warp for colour, the stack for width, Level for balance with the other sources.
6. Route another source into a control (an envelope into Level, a neighbour into a warp's Amount) to
   make it move.

## The table list

The Table box's list, and the arrows beside it, hold the loaded files, then **Factory** (the twenty-four built-in tables), then one
submenu per added folder, its subfolders nested. The arrows walk it in that order, into and out of submenus. A file
loaded by hand stays in the list for every patch until it no longer parses; stepping through a folder adds nothing.

## What to ask before changing it

- A control only appears for the kind that uses it; one a mode makes idle is greyed with its reason,
  not hidden (Key Follow outside Keyed; the pitch cells and the stack in Raw, which plays one part).
- Every control on the card is also in the window.
