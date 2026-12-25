/*
 * Copyright © 2026 Owlet Records
 *
 * This file is part of Feathers.
 *
 * Feathers is free software: you can redistribute it and/or modify it under the
 * terms of the GNU General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
 * See the GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with this program.
 * If not, see <https://www.gnu.org/licenses/>.
 *
 * --- Additional terms under GNU GPL version 3 section 7 ---
 * This file requires preservation of the above copyright notice and author attribution
 * in all copies or substantial portions of this file.
 */


#pragma once

#include "device/registry.h"
#include "fx/fx_tenant.h"
#include "fx/wet_highpass.h"
#include "mod/trig.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

//--------------------------------------------------------------------------------------------------//
// WINDMILL — a windmill the sound blows on.                                                         //
//--------------------------------------------------------------------------------------------------//
//
// WHAT IT IS: the input's loudness is wind, and the wind turns a heavy rotor (one equation, `freeAccelOf`). The rotor's
// sails cut the sound as each one crosses it (a gate, or a resonant lowpass closing), circle it around the head and
// bend its pitch with the tips' speed. A governor pulls the rotor to the song's grid, and with Steps to the rung of a
// ladder of grid rates the wind would spin it to. The turning is published as modulation, sample by sample: the rotor
// is advanced in the mod road's tick, so the curve a route reads is the one that cut the sound. `CONCEPT.md` has the
// concept.
//
// THE NUMBERS THAT DECIDE THE SOUND ARE PURE FUNCTIONS HERE, so a test restates them without the render, and the card
// draws the mill the engine runs.

namespace feathers::fx::windmill {

//--------------------------------------------------------------------------------------------------//
// THE CONTROLS.                                                                                   //
//--------------------------------------------------------------------------------------------------//

enum class Param : int {
	Enabled,
	FeedHits,  ///< Off/On: a hit in the input is a gust
	FeedClock, ///< Off/On: the clock gusts every Rate, while the input sounds
	FeedNotes, ///< Off/On: a played note is a gust, on its own sample (`fx/note_onsets.h`)
	Rate,      ///< the Clock: a musical division — how often the Clock feed gusts, and the Governor's one rate
	Poisson,   ///< Off/On: the clock's gusts fall at random, Rate's step their average gap (Clock only)
	Trig,      ///< the house Trig (`mod/trig.h`): a rise is a gust
	Wind,      ///< 0..1: how hard the sound's loudness pushes
	Gust,      ///< 0..1: how hard each gust shoves the sails
	Breeze,    ///< 0..1: a steady wind of its own
	Mass,      ///< log2(seconds): how long the sails take to spin up and coast down
	Drag,      ///< 0..1: how fast the turning dies (`dragOf`)
	Top,       ///< log2(Hz): the fastest the sails pass, a pass a second at 0
	Track,     ///< Off/On: Top follows the played note, its distance from kTrackRefHz its transposition
	Governor,  ///< 0..1: how hard the sails are held to the grid's rate
	Steps,     ///< Off/On (the Governor's name chip): the target is the ladder's rung the wind would reach
	Triplet,   ///< Off/On: the ladder's rungs are triplets (Steps only)
	Brake,     ///< Off/On: the mill brakes to a stop
	Sails,     ///< 2..8
	Cut,       ///< 0..1: how much a passing sail blocks the sound
	Width,     ///< 0..1: how wide a sail is (`sailWidthOf`)
	Edge,      ///< 0..1: smooth to square edges (`edgeOf`)
	Shade,     ///< Gate or Filter
	Reso,      ///< 0..1: the Filter's resonance (Filter only)
	Circle,    ///< 0..1: how far the sound circles the head as the mill turns
	Doppler,   ///< 0..1: how far the tips bend the pitch
	Whoosh,    ///< 0..1: the air each sail cuts
	Creak,     ///< 0..1: the gears' groan and clicks at slow speeds
	HpWet,     ///< log2(Hz): the wet's highpass (`fx/wet_highpass.h`); bottom off
	SubThru,   ///< Off/On: give back from the dry what HP Wet took
	Mix,       ///< dry to wet, 0..1; under Dub, how much wet beside a whole dry
	Dub,       ///< Mix or Dub (the Mix knob's name chip)
	Seed,      ///< the gusts' spread, the wind's turbulence, the creak's teeth
	kCount,
};

enum class Shade : int { Gate, Filter, kCount };
inline constexpr const char* kShadeNames[] = { "Gate", "Filter" };
inline constexpr const char* kOffOnNames[] = { "Off", "On" };
inline constexpr const char* kMixDubNames[] = { "Mix", "Dub" };
/// THE GOVERNOR's NAME CHIP: Governor (its one Clock rate) or Steps (the ladder) — a named two-way choice, so the chip
/// prints the live value, as Mix/Dub does, and the knob keeps its name.
inline constexpr const char* kStepsNames[] = { "Governor", "Steps" };
inline constexpr int16_t kFeedClockControl = static_cast<int16_t>(Param::FeedClock);
inline constexpr int16_t kStepsControl = static_cast<int16_t>(Param::Steps);
inline constexpr int16_t kShadeControl = static_cast<int16_t>(Param::Shade);
inline constexpr uint32_t kOnBit = 1u << 1;
inline constexpr uint32_t kFilterBit = 1u << static_cast<unsigned>(Shade::Filter);
inline constexpr size_t kDefaultRate = 9; // 1/8
inline constexpr double kFallbackSecondsPerBeat = 0.5;
/// THE CLOCK GUSTS ONLY WHILE THE INPUT SOUNDS: its wind follower above this.
inline constexpr double kClockFloor = 1.0e-3;

//--------------------------------------------------------------------------------------------------//
// THE WIND.                                                                                         //
//--------------------------------------------------------------------------------------------------//

/// THE SOUND's WIND: a peak follower on max(|L|, |R|), rising over kWindAttackSeconds and falling over
/// kWindReleaseSeconds (time constants), read in dB: nothing at kWindFloorDb, a full wind (1) at kWindFullDb, up to
/// kWindMax above it. Wind scales it.
inline constexpr double kWindAttackSeconds = 0.010;
inline constexpr double kWindReleaseSeconds = 0.120;
inline constexpr double kWindFloorDb = -48.0;
inline constexpr double kWindFullDb = -6.0;
inline constexpr double kWindMax = 1.25;
/// THE FOLLOWER IS SILENT under this, exactly.
inline constexpr double kWindSnap = 1.0e-5;
/// THE MILL's OWN SOUNDS (Whoosh, Creak) are at the follower's amplitude over kOwnFloor (-60 dBFS), so they fade with the
/// sound and end, exactly, as it falls under the floor — not a long way down its release.
inline constexpr double kOwnFloor = 1.0e-3;
[[nodiscard]] inline double ownLevelOf(double envelope) noexcept { return std::max(0.0, envelope - kOwnFloor); }
[[nodiscard]] inline double windOf(double envelope) noexcept {
	if (!(envelope > 0.0)) {
		return 0.0;
	}
	const double db = 20.0 * std::log10(envelope);
	return std::clamp((db - kWindFloorDb) / (kWindFullDb - kWindFloorDb), 0.0, kWindMax);
}
/// TURBULENCE: the wind (and the breeze) x (1 + kTurbulence x a seeded smoothed walk at about kTurbulenceHz).
inline constexpr double kTurbulence = 0.15;
inline constexpr double kTurbulenceHz = 0.7;
/// A GUST: the speed jumps by Gust x kGustKick / Mass (an impulse of torque, so a heavy mill moves less), x a seeded
/// 1 +- kGustSpread.
inline constexpr double kGustKick = 0.25;
inline constexpr double kGustSpread = 0.3;

//--------------------------------------------------------------------------------------------------//
// THE ROTOR. Its speed s is the sails' passes a second over Top's: 1 is Top.                          //
//--------------------------------------------------------------------------------------------------//

inline constexpr double kMassLog2Min = -4.0; // 62.5 ms
inline constexpr double kMassLog2Max = 3.0;  // 8 s
inline constexpr double kMassLog2Default = -1.0;
[[nodiscard]] inline double massOf(float log2Seconds) noexcept {
	return std::exp2(std::clamp(static_cast<double>(log2Seconds), kMassLog2Min, kMassLog2Max));
}
inline constexpr double kTopLog2Min = -1.0;              // a pass every 2 s
inline constexpr double kTopLog2Max = 9.965784284662087; // 1 kHz
inline constexpr double kTopLog2Default = 4.0;           // 16 a second
/// KEYTRACK: with Track on, Top sits at the played note's pitch x Top / kTrackRefHz (middle C plays Top itself).
inline constexpr double kTrackRefHz = 261.6255653005986;
[[nodiscard]] inline double topHzOf(float log2Hz, bool track, int key) noexcept {
	const double hz = std::exp2(std::clamp(static_cast<double>(log2Hz), kTopLog2Min, kTopLog2Max));
	if (!track || key < 0) {
		return hz;
	}
	const double note = 440.0 * std::exp2((static_cast<double>(key) - 69.0) / 12.0);
	return std::min(hz * note / kTrackRefHz, 4000.0);
}
/// THE DRAG LAW: a linear share c and a quadratic 1 - c, so a full wind (1) settles at Top for every Drag, and a low
/// Drag spins up on a little wind and coasts long. A Coulomb friction kStatic stops it outright, and holds a still mill
/// against a breeze under it.
inline constexpr double kDragMin = 0.05;
inline constexpr double kStatic = 0.02;
[[nodiscard]] inline double dragOf(float drag) noexcept {
	return kDragMin + (1.0 - kDragMin) * std::clamp(static_cast<double>(drag), 0.0, 1.0);
}
/// THE FREE ROTOR: ds/dt = (D - c s - (1 - c) s^2 - kStatic) / M while it turns (none below zero).
[[nodiscard]] inline double freeAccelOf(double s, double drive, double c, double mass) noexcept {
	return (drive - c * s - (1.0 - c) * s * s - kStatic) / mass;
}
/// WHERE A WIND SETTLES IT: the speed at which the free law balances, 0 when it cannot overcome the friction.
[[nodiscard]] inline double freeSpeedOf(double drive, double c) noexcept {
	const double d = drive - kStatic;
	if (!(d > 0.0)) {
		return 0.0;
	}
	const double q = 1.0 - c;
	if (q < 1.0e-9) {
		return d / c;
	}
	return (-c + std::sqrt(c * c + 4.0 * q * d)) / (2.0 * q);
}
/// THE BRAKE: ds/dt = -(kBrake + 2 s) / M, to a stop.
inline constexpr double kBrake = 2.0;
/// THE FASTEST IT TURNS, in Top's: a gust or the governor may push it past Top, not past this.
inline constexpr double kMaxSpeed = 4.0;
/// THE FASTEST PASS, Hz, whatever asks for more.
inline constexpr double kMaxPassHz = 2000.0;

/// THE GOVERNOR: the speed pulled toward its target over tau = kGovernorShare x Mass, and the phase onto the grid's
/// lines by K = 1 / (4 tau) (critically damped against that pull), the pull's share Governor and the phase's Governor^2.
inline constexpr double kGovernorShare = 0.5;
[[nodiscard]] inline double governorTauOf(double mass) noexcept { return std::max(0.01, kGovernorShare * mass); }
/// THE STEPS LADDER: a pass every whole note, half, quarter, eighth, sixteenth, thirty-second (beats per pass), x 2/3 with
/// Triplet. A rung is left only once the free speed is past the midpoint toward the next by a third of the gap between
/// them (two thirds of an octave from the rung it is on), so a steady sound never flickers between rates.
inline constexpr std::array<double, 6> kStepBeats { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
inline constexpr const char* kStepNames[] = { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32" };
inline constexpr double kStepLeaveOctaves = 2.0 / 3.0;
[[nodiscard]] inline double stepBeatsOf(int rung, bool triplet) noexcept {
	const double b = kStepBeats[static_cast<size_t>(std::clamp(rung, 0, static_cast<int>(kStepBeats.size()) - 1))];
	return triplet ? b * 2.0 / 3.0 : b;
}
/// THE HIGHEST RUNG UNDER TOP (the slowest is always one).
[[nodiscard]] inline int topRungOf(double topHz, double secondsPerBeat, bool triplet) noexcept {
	int top = 0;
	for (int r = 1; r < static_cast<int>(kStepBeats.size()); ++r) {
		if (1.0 / (stepBeatsOf(r, triplet) * secondsPerBeat) <= topHz * (1.0 + 1.0e-9)) {
			top = r;
		}
	}
	return top;
}
/// THE RUNG A FREE SPEED (passes a second) PICKS, from the rung it is on, with the ladder's hysteresis.
[[nodiscard]] inline int rungOf(double freeHz, int current, double topHz, double secondsPerBeat, bool triplet) noexcept {
	const int top = topRungOf(topHz, secondsPerBeat, triplet);
	const int cur = std::clamp(current, 0, top);
	if (!(freeHz > 0.0)) {
		return 0;
	}
	const double at = std::log2(freeHz * stepBeatsOf(0, triplet) * secondsPerBeat); // octaves above the slowest rung
	const double from = static_cast<double>(cur);
	if (std::fabs(at - from) <= kStepLeaveOctaves) {
		return cur;
	}
	return std::clamp(static_cast<int>(std::lround(at)), 0, top);
}

//--------------------------------------------------------------------------------------------------//
// THE SAILS. A sail is a window over each pass, centred on its half.                                 //
//--------------------------------------------------------------------------------------------------//

inline constexpr int kSailsMin = 2;
inline constexpr int kSailsMax = 8;
/// WIDTH: the share of a pass a sail covers, kWidthMin .. 1.
inline constexpr double kWidthMin = 0.05;
[[nodiscard]] inline double sailWidthOf(float width) noexcept {
	return kWidthMin + (1.0 - kWidthMin) * std::clamp(static_cast<double>(width), 0.0, 1.0);
}
/// EDGE: each edge's ramp is (1 - Edge) of the half-width (a raised cosine all across at 0), never shorter than
/// kMinEdgeSeconds at the pass rate, so even a square stab has no step.
inline constexpr double kMinEdgeSeconds = 0.0003;
[[nodiscard]] inline double edgeOf(float edge, double width, double passHz) noexcept {
	const double half = 0.5 * width;
	const double ramp = (1.0 - std::clamp(static_cast<double>(edge), 0.0, 1.0)) * half;
	return std::min(half, std::max(ramp, kMinEdgeSeconds * passHz));
}
/// THE SAIL's SHAPE at pass phase p (0..1): 1 where it covers, 0 where it does not, raised-cosine edges of ramp e.
[[nodiscard]] inline double sailShapeOf(double phase, double width, double ramp) noexcept {
	const double d = std::fabs(phase - std::floor(phase) - 0.5);
	const double half = 0.5 * width;
	if (d >= half) {
		return 0.0;
	}
	const double core = half - ramp;
	if (d <= core || ramp <= 0.0) {
		return 1.0;
	}
	return 0.5 + 0.5 * std::cos(std::numbers::pi * (d - core) / ramp);
}
/// THE GATE: the sound's gain 1 - Cut x shape.
[[nodiscard]] inline double gateGainOf(double shape, float cut) noexcept {
	return 1.0 - std::clamp(static_cast<double>(cut), 0.0, 1.0) * shape;
}
/// THE FILTER: a resonant lowpass closing from kShadeOpenHz by kShadeOctaves x Cut x shape, its Q from Reso; the sound
/// blended into it by min(1, kShadeBlend x Cut x shape), so an open sail is the sound itself, exactly.
inline constexpr double kShadeOpenHz = 18000.0;
inline constexpr double kShadeOctaves = 7.5;
inline constexpr double kShadeBlend = 4.0;
[[nodiscard]] inline double shadeHzOf(double shape, float cut) noexcept {
	return kShadeOpenHz * std::exp2(-kShadeOctaves * std::clamp(static_cast<double>(cut), 0.0, 1.0) * shape);
}
[[nodiscard]] inline double shadeBlendOf(double shape, float cut) noexcept {
	return std::min(1.0, kShadeBlend * std::clamp(static_cast<double>(cut), 0.0, 1.0) * shape);
}
/// THE SVF's DAMPING k = 1 / Q: Q from 0.6 at Reso 0 to 12 at 1, exponentially.
[[nodiscard]] inline double shadeDampingOf(float reso) noexcept {
	const double q = 0.6 * std::pow(20.0, std::clamp(static_cast<double>(reso), 0.0, 1.0));
	return 1.0 / q;
}

//--------------------------------------------------------------------------------------------------//
// AROUND YOU, AND THE MILL's OWN SOUND.                                                              //
//--------------------------------------------------------------------------------------------------//

/// CIRCLE: the source's side, Circle x sin(2 pi turn) (-1 left .. 1 right); the far ear kItdSeconds x |side| late, at
/// 1 - kFarDip x |side| and kShadowShare x |side| of the way into a lowpass at kShadowHz (Marble Run's Binaural, simply).
inline constexpr double kItdSeconds = 0.0007;
inline constexpr double kFarDip = 0.5;
inline constexpr double kShadowShare = 0.8;
inline constexpr double kShadowHz = 2500.0;
/// DOPPLER: both ears' delay Doppler x kDopplerSeconds x (1 - cos(2 pi turn)) / 2 — the tips coming and going.
inline constexpr double kDopplerSeconds = 0.003;
/// THE LINE both hold, samples (a power of two over 3.7 ms at 192 kHz).
inline constexpr int kLineSamples = 1024;
/// WHOOSH: noise, band-passed around kWhooshHz x (1 + kWhooshRise x min(s, 2)), on each sail's leading edge (a bump of
/// kWhooshWidth of a pass), at Whoosh x kWhooshGain x `ownLevelOf` the wind follower x min(1, 2 s).
inline constexpr double kWhooshHz = 350.0;
inline constexpr double kWhooshRise = 4.0;
inline constexpr double kWhooshWidth = 0.08;
inline constexpr double kWhooshGain = 0.6;
/// CREAK, below kCreakTop of Top: a click on each of kCreakTeeth teeth a turn (a ringing knock near kCreakHz, seeded),
/// and a groan (noise in a narrow band at kGroanHz), both at Creak x `ownLevelOf` the wind follower x the slowness 1 - s / kCreakTop,
/// none while the mill is still (under kStillSpeed).
inline constexpr int kCreakTeeth = 12;
inline constexpr double kCreakTop = 0.3;
inline constexpr double kCreakHz = 1100.0;
inline constexpr double kCreakSeconds = 0.015;
inline constexpr double kCreakGain = 1.2;
inline constexpr double kGroanHz = 170.0;
inline constexpr double kGroanGain = 0.35;
inline constexpr double kStillSpeed = 1.0e-3;
inline constexpr double kHpNyquistFraction = 0.45;
inline constexpr float kSnap = 1.0e-15f;

//--------------------------------------------------------------------------------------------------//
// THE DESCRIPTOR.                                                                                  //
//--------------------------------------------------------------------------------------------------//

inline constexpr const char* kTags[] = { "modulation", "tremolo", "chopper", "rotary", "fx" };

inline constexpr device::Traits kTraits {
	.tag = "windmill",
	.name = "Windmill",
	.hasCard = true,     // the hand-written card (`plugin/ui/windmill_card.h`): the mill as the hero
	.hasExpanded = true, // the window (`plugin/ui/windmill_expanded.h`, registered in `expanded_views.cpp`) offers every control
	.perVoiceControl = -1,
	.enableControl = static_cast<int>(Param::Enabled),
	.amountControl = -1,
	.faceControls = 0,
	.tags = kTags,
	// THE THREE OUTPUTS IN ONE ROW of equal cells, each printing its short name (Chop, Spin, Speed): the card's foot is
	// then one row, and the mill keeps the room.
	.outputGridColumns = 3,
};

inline constexpr fx::ParamDesc kParamDescs[] = {
	{.key = "windmill_enabled", .name = "Windmill Enabled",
	 .min = 0.0, .max = 1.0, .def = 1.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Bypass — off removes Windmill from the chain"},
	{.key = "windmill_hits", .name = "Windmill Hits",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Every hit in the sound coming in is a gust that shoves the sails", .shortName = "Hits"},
	{.key = "windmill_clock", .name = "Windmill Clock",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "A gust every Clock step, on the song's grid, while sound is coming in", .shortName = "Clock"},
	{.key = "windmill_notes", .name = "Windmill Notes",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "A gust on every note played into this lane, on the note's own sample", .shortName = "Notes"},
	{.key = "windmill_rate", .name = "Windmill Rate",
	 .min = 0.0, .max = static_cast<double>(device::kDivisionCount) - 1.0, .def = static_cast<double>(kDefaultRate),
	 .stepped = true, .unit = fx::ParamUnit::Choice, .names = device::kDivisionNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The Clock: a step of the song's grid — how often the Clock feed gusts, and the rate the Governor holds "
	            "the sails to (a pass a step)", .shortName = "Clock"},
	{.key = "windmill_poisson", .name = "Windmill Poisson",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The clock's gusts at random rather than on the grid, a Clock step apart on average",
	 .gateControl = kFeedClockControl, .gateMask = kOnBit, .shortName = "Poisson"},
	mod::trigParamDesc("windmill_trig", "Windmill Trig",
	                   mod::trigTooltip<"A gust when it rises — from a route, or a press on the pad.">()),
	{.key = "windmill_wind", .name = "Windmill Wind",
	 .min = 0.0, .max = 1.0, .def = 0.6, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How hard the sound's loudness blows on the sails: the louder it plays, the faster they turn",
	 .shortName = "Wind"},
	{.key = "windmill_gust", .name = "Windmill Gust",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How hard each gust — a hit, a note, the Clock or the Trig — shoves the sails. A heavy mill moves less",
	 .shortName = "Gust"},
	{.key = "windmill_breeze", .name = "Windmill Breeze",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "A steady wind of its own, so the mill keeps turning when the sound does not blow", .shortName = "Breeze"},
	{.key = "windmill_mass", .name = "Windmill Mass",
	 .min = kMassLog2Min, .max = kMassLog2Max, .def = kMassLog2Default, .stepped = false,
	 .unit = fx::ParamUnit::LogSeconds, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How heavy the sails are: how long they take to spin up and to coast down. With the Governor, how long "
	            "they take to slide from one rate to the next", .shortName = "Mass"},
	{.key = "windmill_drag", .name = "Windmill Drag",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How fast the turning dies when the wind drops. Low, a little wind spins it up and it coasts on long; "
	            "high, it follows the wind closely", .shortName = "Drag"},
	{.key = "windmill_top", .name = "Windmill Top",
	 .min = kTopLog2Min, .max = kTopLog2Max, .def = kTopLog2Default, .stepped = false,
	 .unit = fx::ParamUnit::LogHertz, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "The fastest the sails pass — what a full wind spins them to — from a slow sweep to an audio-rate buzz. "
	            "With Track, the buzz follows the note you play", .shortName = "Top"},
	{.key = "windmill_track", .name = "Windmill Track",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Top follows the note played into this lane: middle C plays Top itself, every other note transposes it",
	 .shortName = "Track"},
	{.key = "windmill_governor", .name = "Windmill Governor",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Holds the sails to the song's grid: at 0 the wind alone decides; raised, the speed is pulled toward a "
	            "pass every Clock step; at the top the sails are locked to it, every chop on a line",
	 .shortName = "Governor"},
	{.key = "windmill_steps", .name = "Windmill Steps",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kStepsNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Governor or Steps: the Governor holds the sails to the one Clock rate; Steps, to a ladder of grid rates — "
	            "1/1 up to 1/32, as far as Top — the rung the wind would spin them to: play harder and it climbs. Heard with "
	            "the Governor up",
	 .shortName = "Steps"},
	{.key = "windmill_triplet", .name = "Windmill Triplet",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The ladder's rungs are triplets", .gateControl = kStepsControl, .gateMask = kOnBit,
	 .shortName = "Triplet"},
	{.key = "windmill_brake", .name = "Windmill Brake",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "While on, the mill brakes to a stop, whatever the wind does", .shortName = "Brake"},
	{.key = "windmill_sails", .name = "Windmill Sails",
	 .min = static_cast<double>(kSailsMin), .max = static_cast<double>(kSailsMax), .def = 4.0, .stepped = true,
	 .unit = fx::ParamUnit::Number, .names = {}, .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "How many sails the mill has. The rates count sail passes, so this never changes the rhythm — it changes "
	            "how fast the mill turns for it, and so the circling and the Doppler", .shortName = "Sails"},
	{.key = "windmill_cut", .name = "Windmill Cut",
	 .min = 0.0, .max = 1.0, .def = 0.7, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How much a passing sail blocks the sound, up to all of it", .shortName = "Cut"},
	{.key = "windmill_width", .name = "Windmill Width",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How wide a sail is: narrow, short ticks of shadow; wide, it nearly closes the gap to the next",
	 .shortName = "Width"},
	{.key = "windmill_edge", .name = "Windmill Edge",
	 .min = 0.0, .max = 1.0, .def = 0.2, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How sharp a sail's edges are, from a smooth swelling tremolo to a hard square gate — a stab, never a click",
	 .shortName = "Edge"},
	{.key = "windmill_shade", .name = "Windmill Shade",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kShadeNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "What a sail does to the sound. Gate mutes it; Filter darkens it through a resonant lowpass that closes as "
	            "the sail crosses — the wub of a wobble bass", .shortName = "Shade"},
	{.key = "windmill_reso", .name = "Windmill Reso",
	 .min = 0.0, .max = 1.0, .def = 0.3, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "The Filter's resonance", .gateControl = kShadeControl, .gateMask = kFilterBit, .shortName = "Reso"},
	{.key = "windmill_circle", .name = "Windmill Circle",
	 .min = 0.0, .max = 1.0, .def = 0.3, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How far the sound circles your head as the mill turns — later and duller in the far ear",
	 .shortName = "Circle"},
	{.key = "windmill_doppler", .name = "Windmill Doppler",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How far the sail tips bend the pitch as they come toward you and swing away", .shortName = "Doppler"},
	{.key = "windmill_whoosh", .name = "Windmill Whoosh",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "The air each sail cuts: a swish of noise on every pass, as loud as the sound's wind (a breeze alone makes "
	            "none)", .shortName = "Whoosh"},
	{.key = "windmill_creak", .name = "Windmill Creak",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "The wooden gears groaning and clicking at slow speeds, gone when the mill is still or fast",
	 .shortName = "Creak"},
	{.key = "windmill_hp_wet", .name = "Windmill HP Wet",
	 .min = fx::kWetHighpassLog2Min, .max = fx::kWetHighpassLog2Max, .def = fx::kWetHighpassLog2Min, .stepped = false,
	 .unit = fx::ParamUnit::LogHertz, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "HP: a highpass on the wet only — after the sails, inside the mix, the dry untouched. At the bottom, off",
	 .shortName = "HP"},
	{.key = "windmill_sub_thru", .name = "Windmill Sub Thru",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Gives back from the dry signal what HP took away, so the low end stays whole and unchopped at any Mix; "
	            "inactive while HP is at its bottom", .shortName = "Sub Thru"},
	{.key = "windmill_mix", .name = "Windmill Mix",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Dry to the sound through the sails. Under Dub, how much of it goes in beside a whole dry"},
	{.key = "windmill_dub", .name = "Windmill Dub",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kMixDubNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Mix or Dub: Mix crossfades the dry and the wet; Dub keeps the dry whole and adds the wet beside it, as a "
	            "send — the Mix knob is then how much", .shortName = "Dub"},
	{.key = "windmill_seed", .name = "Windmill Seed",
	 .min = 0.0, .max = 9999.0, .def = 1.0, .stepped = true, .unit = fx::ParamUnit::Number, .names = {},
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The gusts' spread, the wind's turbulence and the gears' teeth — the same seed blows the same way every "
	            "time the patch plays"},
};

static_assert(std::size(kParamDescs) == static_cast<size_t>(Param::kCount));

//--------------------------------------------------------------------------------------------------//
// WHAT A PATCH STORES — the settings only.                                                            //
//--------------------------------------------------------------------------------------------------//

struct Settings {
	bool enabled = true;
	bool feedHits = false;
	bool feedClock = false;
	bool feedNotes = false;
	int rate = static_cast<int>(kDefaultRate);
	bool poisson = false;
	float trig = 0.0f;
	float wind = 0.6f;
	float gust = 0.5f;
	float breeze = 0.0f;
	float mass = static_cast<float>(kMassLog2Default);
	float drag = 0.5f;
	float top = static_cast<float>(kTopLog2Default);
	bool track = false;
	float governor = 0.0f;
	bool steps = false;
	bool triplet = false;
	bool brake = false;
	int sails = 4;
	float cut = 0.7f;
	float width = 0.5f;
	float edge = 0.2f;
	int shade = static_cast<int>(Shade::Gate);
	float reso = 0.3f;
	float circle = 0.3f;
	float doppler = 0.0f;
	float whoosh = 0.0f;
	float creak = 0.0f;
	float hpWet = static_cast<float>(fx::kWetHighpassLog2Min);
	bool subThru = false;
	float mix = 0.5f;
	bool dub = false;
	int seed = 1;

	friend bool operator==(const Settings&, const Settings&) = default;
};

struct State {
	Settings settings {};

	friend bool operator==(const State&, const State&) = default;
};

using Row = std::array<float, static_cast<size_t>(Param::kCount)>;

Row rowOf(const State& state);
State stateOf(const Row& row, size_t fieldsPresent);
float valueOf(const State& state, Param param);
void setValueOf(State* state, Param param, float value);

//--------------------------------------------------------------------------------------------------//
// WHAT THE ENGINE PUBLISHES.                                                                       //
//--------------------------------------------------------------------------------------------------//

/// THE TURNING AS MODULATION, by index into `kOutputs`: how open the sails are (0..1, 1 - the shape that cuts the
/// sound), the sail phase as a sine (-1..1, a cycle a pass), and the speed over Top (0..1). Each hands the host every
/// sample of its tick (`ModOps::renderWindow`).
enum class Out : size_t { Chop, Spin, Speed, kCount };
inline constexpr device::SourceDesc kOutputs[] = {
	{ .key = "windmill_chop", .name = "Windmill Chop", .bipolar = false, .perVoice = false, .shortName = "Chop" },
	{ .key = "windmill_spin", .name = "Windmill Spin", .bipolar = true, .perVoice = false, .shortName = "Spin" },
	{ .key = "windmill_speed", .name = "Windmill Speed", .bipolar = false, .perVoice = false, .shortName = "Speed" },
};
static_assert(std::size(kOutputs) == static_cast<size_t>(Out::kCount));

/// THE READINGS, once a block, for the picture: the rotor's turn (0..1), its speed (in Top's), the governor's target
/// speed (in Top's, -1 none), the wind (0..kWindMax plus breeze), the rung Steps is on (-1 none), the sails, how open
/// they are now, gusts so far (mod 65536), Top (Hz), the pass rate (Hz), and the beat's length (seconds) the ladder's
/// rungs are counted in.
enum class Reading : size_t { Turn, Speed, Target, Wind, Rung, Sails, Open, GustSeq, TopHz, PassHz, SecondsPerBeat, kCount };

extern const device::AudioOps kAudioOps;
extern const device::ModOps kModOps;
extern const device::TextOps kTextOps;
extern const device::NoteOps kNoteOps;

inline constexpr device::Descriptor kDescriptor {
	.traits = kTraits,
	.params = kParamDescs,
	.outputs = kOutputs,
	.audio = &kAudioOps,
	.mod = &kModOps,
	.notes = &kNoteOps,
	.text = &kTextOps,
	.category = device::Category::ModulationFx,
};

} // namespace feathers::fx::windmill
