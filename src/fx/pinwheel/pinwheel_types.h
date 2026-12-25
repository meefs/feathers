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
// PINWHEEL — a pinwheel the sound blows on.                                                         //
//--------------------------------------------------------------------------------------------------//
//
// WHAT IT IS: the input's loudness is wind, and the wind turns a heavy main rotor (one equation, `freeAccelOf`). On it
// sit three spinners, rings of petals; each turns Geared to the main rotor at a Ratio, or Free on a rotor of its own
// (the main rotor's Mass, Drag and Top shifted by its offsets, OWLTT's linked globals). Each petal that passes does
// something to the sound (`Does`: Gate, Filter, Pan, Crush, Repeat), the spinners in series. A governor pulls every
// rotor to the song's grid, and with Steps to the rung of a ladder of grid rates the wind would spin it to. The turning
// is published as modulation, sample by sample: the rotors advance in the mod road's tick, so the curve a route reads
// is the one that acted on the sound. `CONCEPT.md` has the concept.
//
// THE NUMBERS THAT DECIDE THE SOUND ARE PURE FUNCTIONS HERE, so a test restates them without the render, and the card
// draws the flower the engine runs.

namespace feathers::fx::pinwheel {

//--------------------------------------------------------------------------------------------------//
// THE CONTROLS.                                                                                   //
//--------------------------------------------------------------------------------------------------//

inline constexpr int kSpinners = 3;

/// ONE SPINNER's CONTROLS, in this order, kSpinnerFields apart (`spinnerParam`).
enum class Field : int {
	On,      ///< Off/On (the spinner's name chip on its Depth knob)
	Rotor,   ///< Geared or Free
	Ratio,   ///< its turns a main turn, `kRatios` (Geared only)
	MassOff, ///< 0..1, 0.5 neutral: its Mass against the main rotor's (Free only)
	DragOff, ///< 0..1, 0.5 neutral (Free only)
	TopOff,  ///< 0..1, 0.5 neutral (Free only)
	Petals,  ///< 1..8
	Width,   ///< 0..1 (`petalWidthOf`)
	Edge,    ///< 0..1: the petal's outline, round to lotus (`petalOutlineOf`)
	Does,    ///< Gate, Filter, Pan, Crush or Repeat
	Depth,   ///< 0..1: how much
	kCount,
};
inline constexpr int kSpinnerFields = static_cast<int>(Field::kCount);

enum class Param : int {
	Enabled,
	FeedHits,  ///< Off/On: a hit in the input is a gust
	FeedClock, ///< Off/On: the clock gusts every Rate, while the input sounds
	FeedNotes, ///< Off/On: a played note is a gust, on its own sample (`fx/note_onsets.h`)
	Rate,      ///< the Clock: a musical division — how often the Clock feed gusts, and the Governor's one rate (a turn a step)
	Poisson,   ///< Off/On: the clock's gusts fall at random, Rate's step their average gap (Clock only)
	Trig,      ///< the house Trig (`mod/trig.h`): a rise is a gust
	Wind,      ///< 0..1: how hard the sound's loudness pushes
	Gust,      ///< 0..1: how hard each gust shoves the rotors
	Breeze,    ///< 0..1: a steady wind of its own
	Mass,      ///< log2(seconds): the main rotor's
	Drag,      ///< 0..1: the main rotor's (`dragOf`)
	Top,       ///< log2(turns a beat): the fastest the pinwheel turns — the grid (1/1 .. 1/32), then on into Hz (`topRateOf`)
	Track,     ///< Off/On: Top follows the played note, its distance from kTrackRefHz its transposition
	Governor,  ///< 0..1: how hard every rotor is held to the grid's rate
	Steps,     ///< Governor or Steps (the Governor's name chip): the target is the ladder's rung the wind would reach
	Triplet,   ///< Off/On: the ladder's rungs are triplets (Steps only)
	Brake,     ///< Off/On: every rotor brakes to a stop
	Spinner1,  ///< spinner 1's first control (`Field::On`); then 2's and 3's, each kSpinnerFields long
	Doppler = Spinner1 + kSpinners * kSpinnerFields, ///< 0..1: how far the tips bend the pitch, on the main turn
	Air,       ///< 0..1: a breath on each petal's leading edge
	FilterCutoff, ///< 0..1, 0.5 neutral: how far a closed Filter petal closes, every spinner on Filter (the EFFECTS row)
	FilterReso,   ///< 0..1: the Filter's resonance, every spinner on Filter
	CrushBalance, ///< 0..1: Crush's bits (0) against its rate (1), a half both
	RepeatSlice,  ///< Repeat's slice, on the grid (`kSliceNames`)
	PanSpread,    ///< 0..1: how far Pan's full throw goes
	GateFloor,    ///< 0..1: how far down a closed Gate petal cuts, 0 silence
	HpWet,     ///< log2(Hz): the wet's highpass (`fx/wet_highpass.h`); bottom off
	SubThru,   ///< Off/On: give back from the dry what HP took
	Mix,       ///< dry to wet, 0..1; under Dub, how much wet beside a whole dry
	Dub,       ///< Mix or Dub (the Mix knob's name chip)
	Seed,      ///< the gusts' spread and the wind's turbulence
	kCount,
};
[[nodiscard]] constexpr Param spinnerParam(int spinner, Field f) noexcept {
	return static_cast<Param>(static_cast<int>(Param::Spinner1) + spinner * kSpinnerFields + static_cast<int>(f));
}
[[nodiscard]] constexpr int16_t spinnerControl(int spinner, Field f) noexcept {
	return static_cast<int16_t>(spinnerParam(spinner, f));
}

enum class Rotor : int { Geared, Free, kCount };
enum class Does : int { Gate, Filter, Pan, Crush, Repeat, kCount };
inline constexpr const char* kRotorNames[] = { "Geared", "Free" };
inline constexpr const char* kDoesNames[] = { "Gate", "Filter", "Pan", "Crush", "Repeat" };
inline constexpr const char* kOffOnNames[] = { "Off", "On" };
inline constexpr const char* kMixDubNames[] = { "Mix", "Dub" };
/// THE GOVERNOR's NAME CHIP: Governor (its one Clock rate) or Steps (the ladder) — a named two-way choice, so the chip
/// prints the live value, as Mix/Dub does, and the knob keeps its name.
inline constexpr const char* kStepsNames[] = { "Governor", "Steps" };
/// RATIO: a Geared ring's turns a main turn. Every one x 12 is whole, so a ring's phase is continuous with the main
/// rotor's turns kept modulo 12 (`kThetaCycle`).
inline constexpr std::array<double, 7> kRatios { 0.25, 1.0 / 3.0, 0.5, 1.0, 2.0, 3.0, 4.0 };
inline constexpr const char* kRatioNames[] = { "1/4", "1/3", "1/2", "1", "2", "3", "4" };
inline constexpr int kRatioOne = 3;
inline constexpr double kThetaCycle = 12.0;
inline constexpr int16_t kFeedClockControl = static_cast<int16_t>(Param::FeedClock);
inline constexpr int16_t kStepsControl = static_cast<int16_t>(Param::Steps);
inline constexpr uint32_t kOnBit = 1u << 1;
inline constexpr uint32_t kGearedBit = 1u << static_cast<unsigned>(Rotor::Geared);
inline constexpr uint32_t kFreeBit = 1u << static_cast<unsigned>(Rotor::Free);
inline constexpr uint32_t kFilterBit = 1u << static_cast<unsigned>(Does::Filter);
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
/// THE PINWHEEL's OWN SOUND (Air) is at the follower's amplitude over kOwnFloor (-60 dBFS), so it fades with the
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
// A ROTOR. Its speed s is its turns a second over its Top's: 1 is Top.                              //
//--------------------------------------------------------------------------------------------------//

inline constexpr double kMassLog2Min = -4.0; // 62.5 ms
inline constexpr double kMassLog2Max = 3.0;  // 8 s
inline constexpr double kMassLog2Default = -1.0;
[[nodiscard]] inline double massOf(float log2Seconds) noexcept {
	return std::exp2(std::clamp(static_cast<double>(log2Seconds), kMassLog2Min, kMassLog2Max));
}
/// TOP, THE FASTEST THE PINWHEEL TURNS, in log2 turns a beat: up to kTopGridMax it is the grid itself (a turn every 1/1,
/// 1/2, 1/4, 1/8, 1/16 or 1/32: the whole numbers -2 .. 3, the value rounded onto them), and past it it carries on,
/// continuously, into the audio-rate buzz, read in Hz.
inline constexpr double kTopRateMin = -2.0;    // a turn a bar (1/1)
inline constexpr double kTopGridMax = 3.0;     // a turn every 1/32
inline constexpr double kTopRateMax = 9.0;     // 512 turns a beat: 1 kHz at 120 BPM
inline constexpr double kTopRateDefault = 0.0; // a turn a beat (1/4)
inline constexpr const char* kTopGridNames[] = { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32" };
/// THE RATE PLAYED: on the grid, the nearest whole step; past it, as set.
[[nodiscard]] inline double topRateOf(float rate) noexcept {
	const double v = std::clamp(static_cast<double>(rate), kTopRateMin, kTopRateMax);
	return v <= kTopGridMax ? std::round(v) : v;
}
/// KEYTRACK: with Track on, Top is the played note's pitch x Top / kTrackRefHz (middle C plays Top itself).
inline constexpr double kTrackRefHz = 261.6255653005986;
[[nodiscard]] inline double topHzOf(float rate, double secondsPerBeat, bool track, int key) noexcept {
	const double hz = std::exp2(topRateOf(rate)) / std::max(1.0e-3, secondsPerBeat);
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
/// THE FASTEST TURN, Hz, whatever asks for more (a ring's petal passes are this x Petals x Ratio).
inline constexpr double kMaxTurnHz = 1000.0;

/// THE GOVERNOR: the speed pulled toward its target over tau = kGovernorShare x Mass, and the phase onto the grid's
/// lines by K = 1 / (4 tau) (critically damped against that pull), the pull's share Governor and the phase's Governor^2.
inline constexpr double kGovernorShare = 0.5;
[[nodiscard]] inline double governorTauOf(double mass) noexcept { return std::max(0.01, kGovernorShare * mass); }
/// THE STEPS LADDER: a turn every whole note, half, quarter, eighth, sixteenth, thirty-second (beats per pass), x 2/3 with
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
// A PETAL. A petal is a window over each pass, centred on its half.                                 //
//--------------------------------------------------------------------------------------------------//

inline constexpr int kPetalsMin = 1;
inline constexpr int kPetalsMax = 8;
/// WIDTH: the share of a pass a petal covers, kWidthMin .. 1.
inline constexpr double kWidthMin = 0.05;
[[nodiscard]] inline double petalWidthOf(float width) noexcept {
	return kWidthMin + (1.0 - kWidthMin) * std::clamp(static_cast<double>(width), 0.0, 1.0);
}
/// EDGE IS THE PETAL's OUTLINE, and the picture and the sound share it: `petalOutlineOf(u)` is how far out the petal
/// reaches (0 at the ring's inner edge, 1 at its outer) at u across it, from 0 at its side to 1 at its centre line. The
/// picture draws exactly that radially; the sound is cut by exactly that over each pass (`petalShapeOf`).
///   ROUND (Edge 0): sin^2(pi u / 2) — a round petal, a smooth swell, a round tip.
///   LOTUS (Edge 1): an ogee. Its sides bow out low on the petal — the BOW, 1 - (1 - u / kLotusBowWidth)^3, kLotusBow of
///   the height, rising steeply off the side (the hard chop) — then curve in to meet at a sharp point — the SPIRE, a
///   1/x-like approach 1 - (1 - u)^kLotusSpire normalised, its cusp softened over tau (kLotusTipRound) so its slope at
///   the tip is finite.
///   Between, the two blended by Edge.
/// Both the bow's rise and the spire's tau are never shorter than kMinEdgeSeconds at the pass rate (`sideMin`, in u), so
/// even the hardest stab and the sharpest tip have no step.
inline constexpr double kLotusBow = 0.7;
inline constexpr double kLotusBowWidth = 0.25;
inline constexpr double kLotusSpire = 0.35;
inline constexpr double kLotusTipRound = 0.003;
inline constexpr double kMinEdgeSeconds = 0.0003;
[[nodiscard]] inline double lotusBowOf(double u, double sideMin = 0.0) noexcept {
	const double width = std::min(1.0, std::max(kLotusBowWidth, sideMin));
	const double t = 1.0 - std::clamp(u / width, 0.0, 1.0);
	return 1.0 - t * t * t;
}
[[nodiscard]] inline double lotusSpireOf(double u, double sideMin = 0.0) noexcept {
	const double tau = std::max(kLotusTipRound, sideMin);
	const double top = std::pow(1.0 + tau, kLotusSpire) - std::pow(tau, kLotusSpire);
	return 1.0 - (std::pow(1.0 - std::clamp(u, 0.0, 1.0) + tau, kLotusSpire) - std::pow(tau, kLotusSpire)) / top;
}
[[nodiscard]] inline double petalOutlineOf(double u, float edge, double sideMin = 0.0) noexcept {
	const double x = std::clamp(u, 0.0, 1.0);
	const double round = std::sin(0.5 * std::numbers::pi * x) * std::sin(0.5 * std::numbers::pi * x);
	const double lotus = kLotusBow * lotusBowOf(x, sideMin) + (1.0 - kLotusBow) * lotusSpireOf(x, sideMin);
	return round + std::clamp(static_cast<double>(edge), 0.0, 1.0) * (lotus - round);
}
/// THE STEEP PARTS' FLOOR in u, so that each lasts at least kMinEdgeSeconds at `passHz` passes a second over a petal of
/// width w.
[[nodiscard]] inline double sideFloorOf(double width, double passHz) noexcept {
	const double half = 0.5 * width;
	return half > 0.0 ? kMinEdgeSeconds * passHz / half : 1.0;
}
/// HOW FAR ACROSS THE PETAL pass phase p is (0..1, the petal centred on a half): 1 - |p - 1/2| / (w / 2), or -1 outside it.
[[nodiscard]] inline double acrossOf(double phase, double width) noexcept {
	const double d = std::fabs(phase - std::floor(phase) - 0.5);
	const double half = 0.5 * width;
	return d >= half ? -1.0 : 1.0 - d / half;
}
/// THE PETAL's WINDOW at pass phase p: its outline there, 0 outside it.
[[nodiscard]] inline double petalShapeOf(double phase, double width, float edge, double passHz) noexcept {
	const double u = acrossOf(phase, width);
	return u < 0.0 ? 0.0 : petalOutlineOf(u, edge, sideFloorOf(width, passHz));
}
/// GATE: the sound's gain 1 - Depth x shape x (1 - Floor): a closed petal cuts down to Floor (the EFFECTS row's, shared).
[[nodiscard]] inline double gateGainOf(double shape, float depth, float floor = 0.0f) noexcept {
	return 1.0 - std::clamp(static_cast<double>(depth), 0.0, 1.0) * shape * (1.0 - std::clamp(static_cast<double>(floor), 0.0, 1.0));
}
/// FILTER: a resonant lowpass closing from kShadeOpenHz by (kShadeOctaves + kCutoffOctaves x 2 (Cutoff - 1/2)) x Depth x
/// shape — Cutoff, shared, 0.5 neutral, shifts how far a closed petal closes — its Q from Reso (shared); the sound blended
/// into it by min(1, kShadeBlend x Depth x shape), so an open petal is the sound itself, exactly.
inline constexpr double kShadeOpenHz = 18000.0;
inline constexpr double kShadeOctaves = 7.5;
inline constexpr double kCutoffOctaves = 2.0;
inline constexpr double kShadeBlend = 4.0;
[[nodiscard]] inline double shadeHzOf(double shape, float depth, float cutoff = 0.5f) noexcept {
	const double octaves = kShadeOctaves + kCutoffOctaves * 2.0 * (std::clamp(static_cast<double>(cutoff), 0.0, 1.0) - 0.5);
	return kShadeOpenHz * std::exp2(-octaves * std::clamp(static_cast<double>(depth), 0.0, 1.0) * shape);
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

//--------------------------------------------------------------------------------------------------//
// A SPINNER: its rotor, and what its petals do.                                                     //
//--------------------------------------------------------------------------------------------------//

/// A FREE SPINNER's ROTOR is the main one's shifted (OWLTT's linked globals, 0.5 neutral): Mass x 4^(2 (o - 1/2)),
/// Drag + (o - 1/2) clamped, Top x 4^(2 (o - 1/2)) — a quarter to four times, and back.
[[nodiscard]] inline double offsetScaleOf(float offset) noexcept {
	return std::pow(4.0, 2.0 * (std::clamp(static_cast<double>(offset), 0.0, 1.0) - 0.5));
}
[[nodiscard]] inline float offsetDragOf(float drag, float offset) noexcept {
	return std::clamp(drag + (std::clamp(offset, 0.0f, 1.0f) - 0.5f), 0.0f, 1.0f);
}
[[nodiscard]] inline double ratioOf(int index) noexcept {
	return kRatios[static_cast<size_t>(std::clamp(index, 0, static_cast<int>(kRatios.size()) - 1))];
}

/// PAN: the petal throws the sound to one side by Depth x shape x Spread (shared), each pass the other way round (a single petal swings
/// left, then right). Its two ears first lean into their mid by the throw, then are gained by an equal-power law
/// normalised to 1 at the centre, so a petal that is not there leaves the sound itself.
struct PanGains {
	double left = 1.0;
	double right = 1.0;
	double fold = 0.0; ///< how far each ear leans into the mid
};
[[nodiscard]] inline PanGains panGainsOf(double throwTo) noexcept {
	const double p = std::clamp(throwTo, -1.0, 1.0);
	const double a = 0.25 * std::numbers::pi * (1.0 + p);
	return { std::sqrt(2.0) * std::cos(a), std::sqrt(2.0) * std::sin(a), std::fabs(p) };
}
/// CRUSH (its bits whole: `crushStepOf`): at amount a = Depth x shape, the bits' share of it min(1, 2 (1 - Bits/Rate)) and the rate's min(1, 2 Bits/Rate)
/// (the EFFECTS row's balance: 0 all bits, 1 all rate, a half both): 16 - kCrushBits x (its bits' share) bits and a hold of
/// 1 + round(kCrushHold x (its rate's share)) samples, the sound blended into it by min(1, kCrushBlend x a), so an absent
/// petal is the sound itself.
inline constexpr double kCrushBits = 13.0;
inline constexpr double kCrushHold = 15.0;
inline constexpr double kCrushBlend = 4.0;
/// THE BITS ARE WHOLE: 16 - kCrushBits x amount, rounded.
[[nodiscard]] inline double crushStepOf(double amount) noexcept {
	return std::exp2(1.0 - std::round(16.0 - kCrushBits * std::clamp(amount, 0.0, 1.0)));
}
[[nodiscard]] inline int crushHoldOf(double amount) noexcept {
	return 1 + static_cast<int>(std::lround(kCrushHold * std::clamp(amount, 0.0, 1.0)));
}
[[nodiscard]] inline double crushBitsShareOf(float balance) noexcept {
	return std::min(1.0, 2.0 * (1.0 - std::clamp(static_cast<double>(balance), 0.0, 1.0)));
}
[[nodiscard]] inline double crushRateShareOf(float balance) noexcept {
	return std::min(1.0, 2.0 * std::clamp(static_cast<double>(balance), 0.0, 1.0));
}
/// REPEAT: on a petal's leading edge the slice starts where the sound is; while it covers, the slice is read from its
/// start, looping every Slice (the EFFECTS row's, shared, on the song's grid: 1/64 .. 1/4; never more than a quarter of
/// the line), crossfaded over kRepeatSeamSeconds at each loop. A slice held past half the line (a rotor stopped
/// mid-petal: 0.34 s at 48 kHz) is caught afresh, so a stopped pinwheel never loops one slice for ever and its line is
/// never written over a slice still read. The sound blended into the roll by Depth x shape.
inline constexpr std::array<double, 5> kSliceBeats { 0.0625, 0.125, 0.25, 0.5, 1.0 };
inline constexpr const char* kSliceNames[] = { "1/64", "1/32", "1/16", "1/8", "1/4" };
inline constexpr int kSliceDefault = 1; // 1/32
inline constexpr double kRepeatSeamSeconds = 0.0015;
inline constexpr int kRepeatLine = 32768; ///< samples a spinner keeps, per ear
inline constexpr int kRepeatHold = kRepeatLine / 2;
[[nodiscard]] inline int repeatSliceOf(int slice, double secondsPerBeat, double sampleRate) noexcept {
	const double beats = kSliceBeats[static_cast<size_t>(std::clamp(slice, 0, static_cast<int>(kSliceBeats.size()) - 1))];
	return std::clamp(static_cast<int>(std::lround(beats * secondsPerBeat * sampleRate)), 2, kRepeatLine / 4);
}

//--------------------------------------------------------------------------------------------------//
// AROUND YOU, AND THE PINWHEEL's OWN SOUND.                                                          //
//--------------------------------------------------------------------------------------------------//

/// DOPPLER: both ears' delay Doppler x kDopplerSeconds x (1 - cos(2 pi turn)) / 2, on the main rotor's turn.
inline constexpr double kDopplerSeconds = 0.003;
/// THE LINE both ears hold, samples (a power of two over 3.7 ms at 192 kHz).
inline constexpr int kLineSamples = 1024;
/// AIR: on each petal's leading edge, every spinner on, a breath — noise band-passed around kAirHz x (1 + kAirRise x
/// min(s, 2)), falling over min(kAirSeconds, kAirShare of the pass) — at Air x kAirGain x `ownLevelOf` the wind
/// follower, shared among the spinners on.
inline constexpr double kAirHz = 350.0;
inline constexpr double kAirRise = 4.0;
inline constexpr double kAirSeconds = 0.030;
inline constexpr double kAirShare = 0.3;
inline constexpr double kAirGain = 0.6;
inline constexpr double kStillSpeed = 1.0e-3;
inline constexpr double kHpNyquistFraction = 0.45;
inline constexpr float kSnap = 1.0e-15f;

//--------------------------------------------------------------------------------------------------//
// THE DESCRIPTOR.                                                                                  //
//--------------------------------------------------------------------------------------------------//

inline constexpr const char* kTags[] = { "modulation", "tremolo", "chopper", "rotary", "stutter", "fx" };

inline constexpr device::Traits kTraits {
	.tag = "pinwheel",
	.name = "Pinwheel",
	.hasCard = true,     // the hand-written card (`plugin/ui/pinwheel_card.h`): the flower as the hero
	.hasExpanded = true, // the window (`plugin/ui/pinwheel_expanded.h`, registered in `expanded_views.cpp`) offers every control
	.perVoiceControl = -1,
	.enableControl = static_cast<int>(Param::Enabled),
	.amountControl = -1,
	.faceControls = 0,
	.tags = kTags,
	// THE FIVE OUTPUTS IN ONE ROW of equal cells, each printing its short name (1, 2, 3, Spin, Speed).
	.outputGridColumns = 5,
};

/// ONE SPINNER's ROWS, in `Field` order. Its keys are pinwheel_s<N>_<field>.
#define PINWHEEL_SPINNER_ROWS(N, defOn, defRatio, defPetals, defWidth, defEdge, defDoes, defDepth)                      \
	{.key = "pinwheel_s" #N "_on", .name = "Pinwheel " #N " On",                                                         \
	 .min = 0.0, .max = 1.0, .def = (defOn), .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,      \
	 .modulatable = false, .offsetsMayLeaveRange = false,                                                                \
	 .tooltip = "Spinner " #N " on or off: off, its petals do nothing and cost nothing", .shortName = #N},             \
	{.key = "pinwheel_s" #N "_rotor", .name = "Pinwheel " #N " Rotor",                                                   \
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kRotorNames,          \
	 .modulatable = false, .offsetsMayLeaveRange = false,                                                                \
	 .tooltip = "Geared: the ring turns at Ratio x the pinwheel's spin, locked to it and on the grid with it. Free: it "   \
	            "has a rotor of its own, blown by the same wind, with its own Mass, Drag and Top, the spin's shifted",   \
	 .shortName = "Rotor"},                                                                                              \
	{.key = "pinwheel_s" #N "_ratio", .name = "Pinwheel " #N " Ratio",                                                   \
	 .min = 0.0, .max = static_cast<double>(kRatios.size()) - 1.0, .def = (defRatio), .stepped = true,                  \
	 .unit = fx::ParamUnit::Choice, .names = kRatioNames, .modulatable = false, .offsetsMayLeaveRange = false,          \
	 .tooltip = "How many turns the ring makes a turn of the pinwheel's spin: 1/4 to 4. Whole ratios stay on the grid",  \
	 .gateControl = spinnerControl(N - 1, Field::Rotor), .gateMask = kGearedBit, .shortName = "Ratio"},                 \
	{.key = "pinwheel_s" #N "_mass", .name = "Pinwheel " #N " Mass",                                                     \
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},                 \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                                 \
	 .tooltip = "This spinner's own rotor's Mass, against the pinwheel's spin: a half is the same, below lighter (it "    \
	            "spins up and climbs the Steps first), above heavier", .gateControl = spinnerControl(N - 1, Field::Rotor), .gateMask = kFreeBit, \
	 .shortName = "Mass"},                                                                                               \
	{.key = "pinwheel_s" #N "_drag", .name = "Pinwheel " #N " Drag",                                                     \
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},                 \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                                 \
	 .tooltip = "This spinner's own rotor's Drag — how fast its turning dies — against the Drag fader: a half is the "   \
	            "same, below it coasts on longer, above it slows sooner", .gateControl = spinnerControl(N - 1, Field::Rotor), \
	 .gateMask = kFreeBit, .shortName = "Drag"},                                                                         \
	{.key = "pinwheel_s" #N "_top", .name = "Pinwheel " #N " Top",                                                       \
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},                 \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                                 \
	 .tooltip = "This spinner's own rotor's Top, against the pinwheel's: a half is the same, a quarter to four times "   \
	            "as fast",                                                                                               \
	 .gateControl = spinnerControl(N - 1, Field::Rotor), .gateMask = kFreeBit, .shortName = "Top"},                     \
	{.key = "pinwheel_s" #N "_petals", .name = "Pinwheel " #N " Petals",                                                 \
	 .min = static_cast<double>(kPetalsMin), .max = static_cast<double>(kPetalsMax), .def = (defPetals), .stepped = true, \
	 .unit = fx::ParamUnit::Number, .names = {}, .modulatable = false, .offsetsMayLeaveRange = false,                   \
	 .tooltip = "How many petals the ring has, evenly round it: each turn of its rotor, this many passes",               \
	 .shortName = "Petals"},                                                                                             \
	{.key = "pinwheel_s" #N "_width", .name = "Pinwheel " #N " Width",                                                   \
	 .min = 0.0, .max = 1.0, .def = (defWidth), .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},          \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                                 \
	 .tooltip = "How wide a petal is: narrow, a short tick each pass; wide, it nearly closes the gap to the next. Drag "  \
	            "its ring on the picture: outward is wider", .shortName = "Width"},                                     \
	{.key = "pinwheel_s" #N "_edge", .name = "Pinwheel " #N " Edge",                                                     \
	 .min = 0.0, .max = 1.0, .def = (defEdge), .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},           \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                                 \
	 .tooltip = "The petal's outline, and the chop is its shape: at the bottom round, a smooth swell; at the top a lotus, " \
	            "S-curved sides narrowing to a pointed tip — a hard stab, never a click",                                \
	 .shortName = "Edge"},                                                                                               \
	{.key = "pinwheel_s" #N "_does", .name = "Pinwheel " #N " Does",                                                     \
	 .min = 0.0, .max = static_cast<double>(static_cast<int>(Does::kCount) - 1), .def = (defDoes), .stepped = true,    \
	 .unit = fx::ParamUnit::Choice, .names = kDoesNames, .modulatable = false, .offsetsMayLeaveRange = false,           \
	 .tooltip = "What a petal does as it passes. Gate dips the level; Filter closes a resonant lowpass; Pan throws the "  \
	            "sound to one side, each pass the other; Crush takes bits and rate away; Repeat catches a slice and rolls " \
	            "it", .shortName = "Does"},                                                                              \
	{.key = "pinwheel_s" #N "_depth", .name = "Pinwheel " #N " Depth",                                                   \
	 .min = 0.0, .max = 1.0, .def = (defDepth), .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},          \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                                 \
	 .tooltip = "How much a petal does: how far it dips, closes, throws, crushes, or how much of the roll is heard",      \
	 .shortName = "Depth"}


inline constexpr fx::ParamDesc kParamDescs[] = {
	{.key = "pinwheel_enabled", .name = "Pinwheel Enabled",
	 .min = 0.0, .max = 1.0, .def = 1.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Bypass — off removes Pinwheel from the chain"},
	{.key = "pinwheel_hits", .name = "Pinwheel Hits",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Every hit in the sound coming in is a gust that shoves the rotors", .shortName = "Hits"},
	{.key = "pinwheel_clock", .name = "Pinwheel Clock",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "A gust every Clock step, on the song's grid, while sound is coming in", .shortName = "Clock"},
	{.key = "pinwheel_notes", .name = "Pinwheel Notes",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "A gust on every note played into this lane, on the note's own sample", .shortName = "Notes"},
	{.key = "pinwheel_rate", .name = "Pinwheel Rate",
	 .min = 0.0, .max = static_cast<double>(device::kDivisionCount) - 1.0, .def = static_cast<double>(kDefaultRate),
	 .stepped = true, .unit = fx::ParamUnit::Choice, .names = device::kDivisionNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The Clock: a step of the song's grid — how often the Clock feed gusts, and the rate the Governor holds "
	            "the rotors to (a turn a step)", .shortName = "Clock"},
	{.key = "pinwheel_poisson", .name = "Pinwheel Poisson",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The clock's gusts at random rather than on the grid, a Clock step apart on average",
	 .gateControl = kFeedClockControl, .gateMask = kOnBit, .shortName = "Poisson"},
	mod::trigParamDesc("pinwheel_trig", "Pinwheel Trig",
	                   mod::trigTooltip<"A gust when it rises — from a route, or a press on the pad.">()),
	{.key = "pinwheel_wind", .name = "Pinwheel Wind",
	 .min = 0.0, .max = 1.0, .def = 0.6, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How hard the sound's loudness blows on the pinwheel: the louder it plays, the faster it turns",
	 .shortName = "Wind"},
	{.key = "pinwheel_gust", .name = "Pinwheel Gust",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How hard each gust — a hit, a note, the Clock or the Trig — shoves the rotors. A heavy rotor moves less",
	 .shortName = "Gust"},
	{.key = "pinwheel_breeze", .name = "Pinwheel Breeze",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "A steady wind of its own, so the pinwheel keeps turning when the sound does not blow", .shortName = "Breeze"},
	{.key = "pinwheel_mass", .name = "Pinwheel Mass",
	 .min = kMassLog2Min, .max = kMassLog2Max, .def = kMassLog2Default, .stepped = false,
	 .unit = fx::ParamUnit::LogSeconds, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How heavy the pinwheel's spin is: how long it takes to spin up and to coast down, and with the Governor "
	            "to slide from one rate to the next. Every Free spinner's is this, shifted", .shortName = "Mass"},
	{.key = "pinwheel_drag", .name = "Pinwheel Drag",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How fast the turning dies when the wind drops. Low, a little wind spins it up and it coasts on long; "
	            "high, it follows the wind closely", .shortName = "Drag"},
	{.key = "pinwheel_top_rate", .name = "Pinwheel Top",
	 .min = kTopRateMin, .max = kTopRateMax, .def = kTopRateDefault, .stepped = false,
	 .unit = fx::ParamUnit::Number, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "The fastest the pinwheel turns — what a full wind spins it to — on the song's grid, a turn every 1/1 to "
	            "1/32, then on into Hz for an audio-rate buzz. With Track, it follows the note you play", .shortName = "Top"},
	{.key = "pinwheel_track", .name = "Pinwheel Track",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Top follows the note played into this lane: middle C plays Top itself, every other note transposes it",
	 .shortName = "Track"},
	{.key = "pinwheel_governor", .name = "Pinwheel Governor",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Holds the rotors to the song's grid: at 0 the wind alone decides; raised, each is pulled toward a turn "
	            "every Clock step; at the top locked to it, every turn on a line", .shortName = "Governor"},
	{.key = "pinwheel_steps", .name = "Pinwheel Steps",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kStepsNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Governor or Steps: the Governor holds each rotor to the one Clock rate; Steps, to a ladder of grid rates "
	            "— a turn every 1/1 up to 1/32, as far as its Top — the rung the wind would spin it to: play harder and "
	            "it climbs. Heard with the Governor up", .shortName = "Steps"},
	{.key = "pinwheel_triplet", .name = "Pinwheel Triplet",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The ladder's rungs are triplets", .gateControl = kStepsControl, .gateMask = kOnBit,
	 .shortName = "Triplet"},
	{.key = "pinwheel_brake", .name = "Pinwheel Brake",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "While on, every rotor brakes to a stop, whatever the wind does", .shortName = "Brake"},
	PINWHEEL_SPINNER_ROWS(1, 1.0, kRatioOne, 4.0, 0.5, 0.2, 0.0, 0.7),
	PINWHEEL_SPINNER_ROWS(2, 0.0, 2, 4.0, 0.5, 0.0, 2.0, 0.7),
	PINWHEEL_SPINNER_ROWS(3, 0.0, 4, 4.0, 0.25, 1.0, 4.0, 1.0),
	{.key = "pinwheel_doppler", .name = "Pinwheel Doppler",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How far the tips bend the pitch as they come toward you and swing away, on the pinwheel's spin",
	 .shortName = "Doppler"},
	{.key = "pinwheel_air", .name = "Pinwheel Air",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "A breath of air on each petal's leading edge, every spinner on, as loud as the sound's wind (a breeze "
	            "alone makes none)", .shortName = "Air"},
	{.key = "pinwheel_filter_cutoff", .name = "Pinwheel Filter Cutoff",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Filter, every spinner on it: how far a closed petal closes — a half as made, below closing deeper, above "
	            "less, two octaves either way", .shortName = "Cutoff"},
	{.key = "pinwheel_filter_reso", .name = "Pinwheel Filter Reso",
	 .min = 0.0, .max = 1.0, .def = 0.3, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Filter, every spinner on it: the lowpass's resonance — the wub", .shortName = "Reso"},
	{.key = "pinwheel_crush_balance", .name = "Pinwheel Crush Bits Rate",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Crush, every spinner on it: fewer bits at the bottom, a lower rate at the top, both at a half",
	 .shortName = "Bits/Rate"},
	{.key = "pinwheel_repeat_slice", .name = "Pinwheel Repeat Slice",
	 .min = 0.0, .max = static_cast<double>(kSliceBeats.size()) - 1.0, .def = static_cast<double>(kSliceDefault),
	 .stepped = true, .unit = fx::ParamUnit::Choice, .names = kSliceNames, .modulatable = false,
	 .offsetsMayLeaveRange = false,
	 .tooltip = "Repeat, every spinner on it: how long the slice each petal rolls is, on the song's grid",
	 .shortName = "Slice"},
	{.key = "pinwheel_pan_spread", .name = "Pinwheel Pan Spread",
	 .min = 0.0, .max = 1.0, .def = 1.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Pan, every spinner on it: how far a petal's full throw goes, from the centre to all one side",
	 .shortName = "Spread"},
	{.key = "pinwheel_gate_floor", .name = "Pinwheel Gate Floor",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Gate, every spinner on it: how far down a closed petal cuts — silence at the bottom, untouched at the top",
	 .shortName = "Floor"},
	{.key = "pinwheel_hp_wet", .name = "Pinwheel HP Wet",
	 .min = fx::kWetHighpassLog2Min, .max = fx::kWetHighpassLog2Max, .def = fx::kWetHighpassLog2Min, .stepped = false,
	 .unit = fx::ParamUnit::LogHertz, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "HP: a highpass on the wet only — after the petals, inside the mix, the dry untouched. At the bottom, off",
	 .shortName = "HP"},
	{.key = "pinwheel_sub_thru", .name = "Pinwheel Sub Thru",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Gives back from the dry signal what HP took away, so the low end stays whole and unchopped at any Mix; "
	            "inactive while HP is at its bottom", .shortName = "Sub Thru"},
	{.key = "pinwheel_mix", .name = "Pinwheel Mix",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Dry to the sound through the petals. Under Dub, how much of it goes in beside a whole dry"},
	{.key = "pinwheel_dub", .name = "Pinwheel Dub",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kMixDubNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Mix or Dub: Mix crossfades the dry and the wet; Dub keeps the dry whole and adds the wet beside it, as a "
	            "send — the Mix knob is then how much", .shortName = "Dub"},
	{.key = "pinwheel_seed", .name = "Pinwheel Seed",
	 .min = 0.0, .max = 9999.0, .def = 1.0, .stepped = true, .unit = fx::ParamUnit::Number, .names = {},
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The gusts' spread and the wind's turbulence — the same seed blows the same way every time the patch "
	            "plays"},
};
#undef PINWHEEL_SPINNER_ROWS

static_assert(std::size(kParamDescs) == static_cast<size_t>(Param::kCount));

//--------------------------------------------------------------------------------------------------//
// WHAT A PATCH STORES — the settings only.                                                            //
//--------------------------------------------------------------------------------------------------//

struct SpinnerSettings {
	bool on = false;
	int rotor = static_cast<int>(Rotor::Geared);
	int ratio = kRatioOne;
	float massOff = 0.5f;
	float dragOff = 0.5f;
	float topOff = 0.5f;
	int petals = 4;
	float width = 0.5f;
	float edge = 0.2f;
	int does = static_cast<int>(Does::Gate);
	float depth = 0.7f;

	friend bool operator==(const SpinnerSettings&, const SpinnerSettings&) = default;
};

/// EACH SPINNER's DEFAULTS, its declaration's: spinner 1 on, Gate, Geared at 1; 2 an auto-pan at 1/2; 3 a roll at 2.
[[nodiscard]] SpinnerSettings spinnerDefaults(int spinner);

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
	float topRate = static_cast<float>(kTopRateDefault);
	bool track = false;
	float governor = 0.0f;
	bool steps = false;
	bool triplet = false;
	bool brake = false;
	std::array<SpinnerSettings, kSpinners> spinners { spinnerDefaults(0), spinnerDefaults(1), spinnerDefaults(2) };
	float doppler = 0.0f;
	float air = 0.0f;
	float filterCutoff = 0.5f;
	float filterReso = 0.3f;
	float crushBalance = 0.5f;
	int repeatSlice = kSliceDefault;
	float panSpread = 1.0f;
	float gateFloor = 0.0f;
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

/// THE TURNING AS MODULATION, by index into `kOutputs`: each spinner's petal window (0..1, 1 while a petal acts),
/// whichever rotor drives it; the main rotor's angle as a sine (-1..1, a cycle a turn) and its speed over Top (0..1).
/// Each hands the host every sample of its tick (`ModOps::renderWindow`).
enum class Out : size_t { Spinner1, Spinner2, Spinner3, Spin, Speed, kCount };
/// EACH SPINNER's COLOUR, the mock's --spin1..3 (a device file cannot read the UI's tokens: test_rack_editor holds
/// these to `tokens::kSpin1..3`), worn by its output chip.
inline constexpr std::array<uint32_t, kSpinners> kSpinnerHues { 0xffE8483Fu, 0xffF2933Au, 0xff39FF6Eu };
inline constexpr device::SourceDesc kOutputs[] = {
	{ .key = "pinwheel_spinner1", .name = "Pinwheel 1", .bipolar = false, .perVoice = false, .shortName = "1", .hue = kSpinnerHues[0] },
	{ .key = "pinwheel_spinner2", .name = "Pinwheel 2", .bipolar = false, .perVoice = false, .shortName = "2", .hue = kSpinnerHues[1] },
	{ .key = "pinwheel_spinner3", .name = "Pinwheel 3", .bipolar = false, .perVoice = false, .shortName = "3", .hue = kSpinnerHues[2] },
	{ .key = "pinwheel_spin", .name = "Pinwheel Spin", .bipolar = true, .perVoice = false, .shortName = "Spin" },
	{ .key = "pinwheel_speed", .name = "Pinwheel Speed", .bipolar = false, .perVoice = false, .shortName = "Speed" },
};
static_assert(std::size(kOutputs) == static_cast<size_t>(Out::kCount));

/// THE READINGS, once a block, for the picture: the main rotor's turns (0..kThetaCycle), its speed (in Top's), the
/// governor's target (in Top's, -1 none), the wind, the main rung (-1 none), Top (Hz), the main turn rate (Hz), the beat's
/// length (seconds), gusts so far (mod 65536), whether the host gives a tempo; then per spinner (kSpinnerReadings each): its ring's angle (0..1 of a
/// turn), its petal window now, its rotor's speed (in its Top's), its rung (-1 none), and its turn rate (Hz).
inline constexpr size_t kSpinnerReadings = 5;
enum class Reading : size_t {
	Theta,
	Speed,
	Target,
	Wind,
	Rung,
	TopHz,
	TurnHz,
	SecondsPerBeat,
	GustSeq,
	HaveTempo, ///< 1 while the host gives a tempo, else 0 (Top then reads in Hz)
	Spinners,
	kCount = Spinners + kSpinners * kSpinnerReadings,
};
enum class SpinnerReading : size_t { Angle, Shape, Speed, Rung, TurnHz };
[[nodiscard]] constexpr size_t spinnerReading(int spinner, SpinnerReading r) noexcept {
	return static_cast<size_t>(Reading::Spinners) + static_cast<size_t>(spinner) * kSpinnerReadings + static_cast<size_t>(r);
}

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

} // namespace feathers::fx::pinwheel
