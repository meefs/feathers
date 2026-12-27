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
// WHAT IT IS: the input's loudness is wind, and the wind turns three rotors of petals (one equation each, `freeAccelOf`).
// Rotor 1 is the master, always wind-driven; rotors 2 and 3 are Geared to it at a Ratio, or Free, each with its own
// Mass, Drag, Top and governor. Five effects sit in series — Repeat, Crush, Filter, Gate, Pan — each driven by the
// rotors routed to it, by the largest of their petal windows. A rotor's petals can be told apart by its Symmetry zone
// (each petal's width, edge and place, from golden sequences). The turning is published as modulation, sample by
// sample: the rotors advance in the mod road's tick, so the curve a route reads is the one that acted on the sound.
// `CONCEPT.md` has the concept.
//
// THE NUMBERS THAT DECIDE THE SOUND ARE PURE FUNCTIONS HERE, so a test restates them without the render, and the card
// draws the flower the engine runs.

namespace feathers::fx::pinwheel {

//--------------------------------------------------------------------------------------------------//
// THE CONTROLS.                                                                                   //
//--------------------------------------------------------------------------------------------------//

inline constexpr int kRotors = 3;
inline constexpr int kEffects = 5;

/// A ROTOR's CONTROLS. Rotor 1 (the master) has no Clutch or Ratio of its own (`rotorParam` answers kNoParam for them).
enum class RField : int { On, Clutch, Ratio, Mass, Drag, Top, Track, Drive, Governor, Steps, Petals, Width, Edge,
	                      SymZone, SymWidth, SymEdge, SymPhase, SymAsym, SymTwist, Spread, kCount };
/// AN EFFECT's CONTROLS: its Depth, up to two settings, and a route chip a rotor.
enum class Effect : int { Repeat, Crush, Filter, Gate, Pan, kCount };
inline constexpr const char* kEffectNames[] = { "Repeat", "Crush", "Filter", "Gate", "Pan" };

enum class Param : int {
	Enabled,
	FeedHits,  ///< Off/On: a hit in the input is a gust
	FeedClock, ///< Off/On: the clock gusts every Rate, sound or no sound
	FeedNotes, ///< Off/On: a played note is a gust, on its own sample (`fx/note_onsets.h`)
	Rate,      ///< the Clock: a musical division — how often the Clock feed gusts, and a governor's one rate (a turn a step)
	Poisson,   ///< Off/On: the clock's gusts fall at random, Rate's step their average gap (Clock only)
	Trig,      ///< the house Trig (`mod/trig.h`): a rise is a gust
	Wind,      ///< 0..1: how hard the sound's loudness pushes
	Gust,      ///< 0..1: how hard each gust shoves the rotors
	Breeze,    ///< 0..1: a steady wind of its own
	Depth,     ///< 0..1: how hard the petals act — every effect's Depth, scaled
	Brake,     ///< Off/On: every rotor brakes to a stop
	BrakeTime, ///< log2 s: how long the Brake takes to stop a rotor of the default Mass from its Top
	Retrig,    ///< Off/On: a note snaps every rotor's angle back to its start (Phase)
	RetrigMode, ///< Phase (speeds carry on) / Restart (every rotor's speed to 0 as well): what a retrigger resets
	Phase,     ///< 0..1 of a turn: where a retrigger lands, and an offset of the whole pattern
	CrownOn,    ///< Off/On: the crown ring, an audio-rate spinner at the sound's own pitch
	CrownNum,   ///< 1..kCrownRatioMax: its turns per cycle of the pitch are Num / Den
	CrownDen,   ///< 1..kCrownRatioMax
	CrownGlide, ///< log2 s, off at the bottom: how long the heard pitch takes to slide to a new one
	CrownDepth, ///< 0..1: how deep its ring-modulation cuts
	// ROTOR 1, the master: its On, then from Mass on (no Rotor, no Ratio).
	R1On, R1Mass, R1Drag, R1Top, R1Track, R1Drive, R1Governor, R1Steps, R1Petals, R1Width, R1Edge,
	R1SymZone, R1SymWidth, R1SymEdge, R1SymPhase, R1SymAsym, R1SymTwist, R1Spread,
	// ROTORS 2 AND 3: clutched to rotor 1 at a Ratio, from rigid (1) to free on their own Mass, Drag, Top and governor (0).
	R2On, R2Clutch, R2Ratio, R2Mass, R2Drag, R2Top, R2Track, R2Drive, R2Governor, R2Steps, R2Petals, R2Width, R2Edge,
	R2SymZone, R2SymWidth, R2SymEdge, R2SymPhase, R2SymAsym, R2SymTwist, R2Spread,
	R3On, R3Clutch, R3Ratio, R3Mass, R3Drag, R3Top, R3Track, R3Drive, R3Governor, R3Steps, R3Petals, R3Width, R3Edge,
	R3SymZone, R3SymWidth, R3SymEdge, R3SymPhase, R3SymAsym, R3SymTwist, R3Spread,
	// THE EFFECTS, in their order in the chain: Repeat, Crush, Filter, Gate, Pan.
	RepeatDepth, RepeatSlice, RepeatDecay, RepeatPitch, RepeatReverse, RepeatStutter, RepeatR1, RepeatR2, RepeatR3,
	CrushDepth, CrushBalance, CrushJitter, CrushTone, CrushFold, CrushMix, CrushR1, CrushR2, CrushR3,
	FilterDepth, FilterType, FilterHz, FilterReso, FilterDrive, FilterKey, FilterSlope, FilterR1, FilterR2, FilterR3,
	GateDepth, GateInvert, GateSmooth, GateDuck, GateHold, GateShape, GateR1, GateR2, GateR3,
	PanDepth, PanSpread, PanWidth, PanMode, PanHaas, PanR1, PanR2, PanR3,
	Doppler,   ///< 0..1: how far the tips bend the pitch, on rotor 1's turn
	Air,       ///< 0..1: a breath on each petal's leading edge
	HpWet,     ///< log2(Hz): the wet's highpass (`fx/wet_highpass.h`); bottom off
	SubThru,   ///< Off/On: give back from the dry what HP took
	Mix,       ///< dry to wet, 0..1; under Dub, how much wet beside a whole dry
	Dub,       ///< Mix or Dub (the Mix knob's name chip)
	Seed,      ///< the gusts' spread and the wind's turbulence
	kCount,
};
inline constexpr int kNoParam = -1;
/// ROTOR k's FIELD f as a Param, or kNoParam (rotor 1's Clutch and Ratio).
[[nodiscard]] constexpr int rotorParamIndex(int rotor, RField f) noexcept {
	const int fi = static_cast<int>(f);
	if (rotor == 0) {
		if (f == RField::Clutch || f == RField::Ratio) {
			return kNoParam;
		}
		return static_cast<int>(Param::R1On) + (fi == 0 ? 0 : fi - 2);
	}
	const int base = rotor == 1 ? static_cast<int>(Param::R2On) : static_cast<int>(Param::R3On);
	return base + fi;
}
[[nodiscard]] constexpr Param rotorParam(int rotor, RField f) noexcept { return static_cast<Param>(rotorParamIndex(rotor, f)); }
[[nodiscard]] constexpr int16_t rotorControl(int rotor, RField f) noexcept { return static_cast<int16_t>(rotorParamIndex(rotor, f)); }
/// EFFECT e's DEPTH, ITS SETTINGS IN THEIR ORDER ON ITS ROW (kNoParam past the last) AND ITS ROUTE CHIP FOR ROTOR 1.
inline constexpr size_t kEffectSettings = 6;
struct EffectParams {
	Param depth;
	std::array<int, kEffectSettings> setting;
	Param route1;
};
inline constexpr int P(Param p) { return static_cast<int>(p); }
inline constexpr std::array<EffectParams, kEffects> kEffectParams { {
	{ Param::RepeatDepth,
	  { P(Param::RepeatSlice), P(Param::RepeatDecay), P(Param::RepeatPitch), P(Param::RepeatReverse), P(Param::RepeatStutter), kNoParam },
	  Param::RepeatR1 },
	{ Param::CrushDepth,
	  { P(Param::CrushBalance), P(Param::CrushJitter), P(Param::CrushTone), P(Param::CrushFold), P(Param::CrushMix), kNoParam },
	  Param::CrushR1 },
	{ Param::FilterDepth,
	  { P(Param::FilterType), P(Param::FilterHz), P(Param::FilterReso), P(Param::FilterDrive), P(Param::FilterKey), P(Param::FilterSlope) },
	  Param::FilterR1 },
	{ Param::GateDepth,
	  { P(Param::GateInvert), P(Param::GateSmooth), P(Param::GateDuck), P(Param::GateHold), P(Param::GateShape), kNoParam },
	  Param::GateR1 },
	{ Param::PanDepth, { P(Param::PanSpread), P(Param::PanWidth), P(Param::PanMode), P(Param::PanHaas), kNoParam, kNoParam },
	  Param::PanR1 },
} };
/// EACH EFFECT's SETTINGS BY NAME, their index in its `setting` list and its `EffectSettings::v`.
namespace set {
inline constexpr size_t kSlice = 0, kDecay = 1, kPitch = 2, kReverse = 3, kStutter = 4;               // Repeat
inline constexpr size_t kBalance = 0, kJitter = 1, kTone = 2, kFold = 3, kMix = 4;                     // Crush
inline constexpr size_t kType = 0, kHz = 1, kReso = 2, kDrive = 3, kKey = 4, kSlope = 5;               // Filter
inline constexpr size_t kInvert = 0, kSmooth = 1, kDuck = 2, kHold = 3, kShape = 4;                    // Gate
inline constexpr size_t kSpread = 0, kWidth = 1, kMode = 2, kHaas = 3;                                 // Pan
} // namespace set
[[nodiscard]] constexpr Param effectRoute(Effect e, int rotor) noexcept {
	return static_cast<Param>(static_cast<int>(kEffectParams[static_cast<size_t>(e)].route1) + rotor);
}

inline constexpr const char* kOffOnNames[] = { "Off", "On" };
inline constexpr const char* kMixDubNames[] = { "Mix", "Dub" };
/// THE GOVERNOR's NAME CHIP: Governor (its one Clock rate) or Steps (the ladder) — a named two-way choice, so the chip
/// prints the live value, as Mix/Dub does, and the knob keeps its name.
inline constexpr const char* kStepsNames[] = { "Governor", "Steps" };
/// RATIO: a Geared rotor's turns a turn of rotor 1. Every one x 12 is whole, so a rotor's phase is continuous with rotor
/// 1's turns kept modulo 12 (`kThetaCycle`).
inline constexpr std::array<double, 7> kRatios { 0.25, 1.0 / 3.0, 0.5, 1.0, 2.0, 3.0, 4.0 };
inline constexpr const char* kRatioNames[] = { "1/4", "1/3", "1/2", "1", "2", "3", "4" };
inline constexpr int kRatioOne = 3;
/// THE CROWN's RATIO, NUM / DEN: each 1 to FM Source's own kRatioMax (32), whole numbers. As FM's, so the two ratio
/// cells read alike; a crown past the top of hearing fades out (`crownNyquistFadeOf`), so the top of the range is safe.
inline constexpr double kCrownRatioMax = 32.0;
[[nodiscard]] inline double crownRatioOf(int num, int den) noexcept {
	return static_cast<double>(std::clamp(num, 1, static_cast<int>(kCrownRatioMax)))
	       / static_cast<double>(std::clamp(den, 1, static_cast<int>(kCrownRatioMax)));
}
/// THE CROWN NEAR NYQUIST: full below kCrownFadeFrom x the sample rate, none at or above kCrownFadeTo x it, a smoothstep
/// between, so the ring fades to the dry sound instead of aliasing; and smoothed in time (kCrownFadeSeconds, a one-pole)
/// so a new pitch that crosses the band does not step it.
inline constexpr double kCrownFadeFrom = 0.40;
inline constexpr double kCrownFadeTo = 0.45;
inline constexpr double kCrownFadeSeconds = 0.005;
inline constexpr double kCrownFadeLand = 1.0e-7; ///< within this of where it is going, it is there
/// THE CROWN's GLIDE: a one-pole on log2 of the pitch the ear reports (Pond's Size glide, the house's), its time
/// constant from off (the bottom, LogSeconds' own "off": today's instant jump) to 4 s. The crown and every rotor
/// tracking Pitch read the glided pitch; the window's note readout reads the ear itself.
inline constexpr double kCrownGlideLog2Min = -10.0; // off (about 1 ms, read "off")
inline constexpr double kCrownGlideLog2Max = 2.0;   // 4 s
[[nodiscard]] inline bool crownGlideOff(double log2Seconds) noexcept {
	return log2Seconds <= kCrownGlideLog2Min + 1.0e-4;
}
/// ITS ONE-POLE's STEP A SAMPLE at `log2Seconds`: 1 - exp(-1 / (T fs)).
[[nodiscard]] inline double crownGlideStepOf(double log2Seconds, double sampleRate) noexcept {
	const double t = std::exp2(std::clamp(log2Seconds, kCrownGlideLog2Min, kCrownGlideLog2Max));
	return 1.0 - std::exp(-1.0 / (t * sampleRate));
}
[[nodiscard]] inline double crownNyquistFadeOf(double hz, double sampleRate) noexcept {
	const double x = std::clamp((kCrownFadeTo * sampleRate - hz) / ((kCrownFadeTo - kCrownFadeFrom) * sampleRate), 0.0, 1.0);
	return x * x * (3.0 - 2.0 * x);
}
inline constexpr double kThetaCycle = 12.0;
inline constexpr int16_t kFeedClockControl = static_cast<int16_t>(Param::FeedClock);
inline constexpr uint32_t kOnBit = 1u << 1;
/// THE CLUTCH (rotors 2 and 3): at 1 a rigid lock on Ratio x rotor 1, phase and all; at 0 free on the rotor's own law;
/// between, it slips — ds/dt = (1 - Clutch) x its own law + Clutch x (target' - s) / (kClutchTau x Mass), the target its
/// speed at Ratio x rotor 1's turn rate, target' that plus a phase pull weighted ((Clutch - kClutchPhaseFrom) /
/// (1 - kClutchPhaseFrom))^2 from kClutchPhaseFrom up (the turn's error over kClutchPhaseSeconds), so only a nearly
/// engaged clutch holds the beat. A gust's kick, its own torque, is (1 - Clutch) of it.
inline constexpr double kClutchTau = 0.25;
inline constexpr double kClutchPhaseFrom = 0.8;
inline constexpr double kClutchPhaseSeconds = 0.25;
[[nodiscard]] inline double clutchPhaseWeightOf(double clutch) noexcept {
	const double u = std::clamp((clutch - kClutchPhaseFrom) / (1.0 - kClutchPhaseFrom), 0.0, 1.0);
	return u * u;
}
inline constexpr size_t kDefaultRate = 9; // 1/8
inline constexpr double kFallbackSecondsPerBeat = 0.5;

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
/// WHAT A ROTOR's TOP FOLLOWS: nothing, the played note, or the pitch the crown's ear hears in the sound.
enum class Track : int { Off, Note, Pitch, kCount };
inline constexpr const char* kTrackNames[] = { "Off", "Note", "Pitch" };
/// WHAT A RETRIGGER RESETS: Phase snaps the angles (speeds carry on); Restart snaps them and stops every rotor dead, so
/// each note winds the pattern up from rest over Mass, Wind, Drive and Governor.
enum class RetrigMode : int { Phase, Restart, kCount };
inline constexpr const char* kRetrigModeNames[] = { "Phase", "Restart" };
/// THE CROWN: an audio-rate spinner at the heard pitch x Ratio. Its window is confidence x (1 - cos 2 pi turn) / 2, a
/// smooth ring the clearer the pitch the deeper (the Crown output).
/// ITS EFFECT, FROM NONE THROUGH AM TO A TRUE RING, one smooth law: with e = Crown Depth x overall x confidence, the sound
/// x ((1 - e) + e cos 2 pi turn). At e = 0 the sound itself; at 1/2 a full AM, (1 + cos) / 2, dipping to silence once a
/// cycle; at 1 a ring modulation, x cos 2 pi turn — the carrier gone, only the sidebands. Linear in e between, so the
/// carrier fades out as the sidebands grow. Self-contained (`crownGainOf`), so the effect can change on its own.
[[nodiscard]] inline double crownWindowOf(double turn, double confidence) noexcept {
	return std::clamp(confidence, 0.0, 1.0) * 0.5 * (1.0 - std::cos(6.283185307179586 * (turn - std::floor(turn))));
}
[[nodiscard]] inline double crownGainOf(double turn, double amount) noexcept {
	const double e = std::clamp(amount, 0.0, 1.0);
	return (1.0 - e) + e * std::cos(6.283185307179586 * (turn - std::floor(turn)));
}
inline constexpr double kCrownDepthDefault = 0.7;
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
/// HOW LONG A ROTOR COASTS FROM TOP TO A STOP with no wind, seconds: M x the integral over s from 0 to 1 of
/// ds / (c s + (1 - c) s^2 + kStatic) — what Drag means in time, at a Mass (Simpson's rule, kCoastSteps panels).
inline constexpr int kCoastSteps = 256;
[[nodiscard]] inline double coastSecondsOf(double massSeconds, double c) noexcept {
	const auto f = [&](double s) { return 1.0 / (c * s + (1.0 - c) * s * s + kStatic); };
	const double h = 1.0 / kCoastSteps;
	double sum = f(0.0) + f(1.0);
	for (int i = 1; i < kCoastSteps; ++i) {
		sum += (i % 2 == 1 ? 4.0 : 2.0) * f(h * i);
	}
	return massSeconds * sum * h / 3.0;
}
/// DRIVE: the rotor motored as a full wind would blow it, so it settles at its Top (`freeSpeedOf(kDriveWind) = 1`).
inline constexpr double kDriveWind = 1.0 + kStatic;
/// THE BRAKE IS A TORQUE, set by Brake Time T: how long it takes to stop a rotor of the default Mass M0 from its Top.
/// The shoes clamp harder on a heavier rotor, as the square root of its Mass, so the deceleration is
///   ds/dt = -sqrt(M0 / M) / T,
/// constant to the stop: a rotor at speed s stops in s x T x sqrt(M / M0) — exactly T from Top at the default Mass, a
/// little longer for a heavier one (twice the time at four times the Mass).
inline constexpr double kBrakeLog2Min = -6.643856189774724; // 10 ms
inline constexpr double kBrakeLog2Max = 2.0;                // 4 s
inline constexpr double kBrakeLog2Default = -3.0;           // 125 ms
[[nodiscard]] inline double brakeSecondsOf(float log2Seconds) noexcept {
	return std::exp2(std::clamp(static_cast<double>(log2Seconds), kBrakeLog2Min, kBrakeLog2Max));
}
[[nodiscard]] inline double brakeDecelOf(double massSeconds, double brakeSeconds) noexcept {
	const double m0 = std::exp2(kMassLog2Default);
	return std::sqrt(m0 / std::max(1.0e-6, massSeconds)) / std::max(1.0e-6, brakeSeconds);
}
/// HOW LONG THE BRAKE STOPS A ROTOR OF MASS M FROM SPEED s (in Top's).
[[nodiscard]] inline double brakeStopSecondsOf(double speed, double massSeconds, double brakeSeconds) noexcept {
	return std::max(0.0, speed) / brakeDecelOf(massSeconds, brakeSeconds);
}
/// THE FASTEST IT TURNS, in Top's: a gust or the governor may push it past Top, not past this.
inline constexpr double kMaxSpeed = 4.0;
/// THE FASTEST TURN, Hz, whatever asks for more (a ring's petal passes are this x Petals x Ratio).
inline constexpr double kMaxTurnHz = 1000.0;

/// THE GOVERNOR: the speed pulled toward its target over tau = kGovernorShare x Mass, and the phase onto the grid's
/// lines by K = 1 / (4 tau) (critically damped against that pull), the pull's share Governor and the phase's Governor^2.
inline constexpr double kGovernorShare = 0.5;
[[nodiscard]] inline double governorTauOf(double mass) noexcept { return std::max(0.01, kGovernorShare * mass); }
/// THE STEPS LADDER: a turn every whole note, half, quarter, eighth, sixteenth, thirty-second (beats a turn), straight
/// rungs only — triplets come from the petals (3 petals on a 1/4 turn chop eighth triplets, 6 sixteenth triplets). A
/// rung is left only once the free speed is past the midpoint toward the next by a third of the gap between
/// them (two thirds of an octave from the rung it is on), so a steady sound never flickers between rates.
inline constexpr std::array<double, 6> kStepBeats { 4.0, 2.0, 1.0, 0.5, 0.25, 0.125 };
inline constexpr const char* kStepNames[] = { "1/1", "1/2", "1/4", "1/8", "1/16", "1/32" };
inline constexpr double kStepLeaveOctaves = 2.0 / 3.0;
[[nodiscard]] inline double stepBeatsOf(int rung) noexcept {
	const double b = kStepBeats[static_cast<size_t>(std::clamp(rung, 0, static_cast<int>(kStepBeats.size()) - 1))];
	return b;
}
/// THE HIGHEST RUNG UNDER TOP (the slowest is always one).
[[nodiscard]] inline int topRungOf(double topHz, double secondsPerBeat) noexcept {
	int top = 0;
	for (int r = 1; r < static_cast<int>(kStepBeats.size()); ++r) {
		if (1.0 / (stepBeatsOf(r) * secondsPerBeat) <= topHz * (1.0 + 1.0e-9)) {
			top = r;
		}
	}
	return top;
}
/// THE RUNG A FREE SPEED (passes a second) PICKS, from the rung it is on, with the ladder's hysteresis.
[[nodiscard]] inline int rungOf(double freeHz, int current, double topHz, double secondsPerBeat) noexcept {
	const int top = topRungOf(topHz, secondsPerBeat);
	const int cur = std::clamp(current, 0, top);
	if (!(freeHz > 0.0)) {
		return 0;
	}
	const double at = std::log2(freeHz * stepBeatsOf(0) * secondsPerBeat); // octaves above the slowest rung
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
///   LOTUS (Edge kLotusEdge, 0.6): an ogee. Its sides bow out low on the petal — the BOW, 1 - (1 - u / kLotusBowWidth)^3, kLotusBow of
///   the height, rising steeply off the side (the hard chop) — then curve in to meet at a sharp point — the SPIRE, a
///   1/x-like approach 1 - (1 - u)^kLotusSpire normalised, its cusp softened over tau (kLotusTipRound) so its slope at
///   the tip is finite.
///   SQUARE (Edge 1): a hard gate — min(1, u / w), w = max(kSquareRise, the floor): it rises off each side over w and
///   holds flat across the petal, square-shouldered, only the floor slowing its sides.
///   Between: round to lotus linearly over 0 .. kLotusEdge (t = Edge / kLotusEdge, exactly today's old law), then lotus
///   to square linearly over kLotusEdge .. 1, the lotus's tip flattening as its sides go vertical.
/// Both the bow's rise and the spire's tau are never shorter than kMinEdgeSeconds at the pass rate (`sideMin`, in u), so
/// even the hardest stab and the sharpest tip have no step.
inline constexpr double kLotusBow = 0.7;
inline constexpr double kLotusBowWidth = 0.25;
inline constexpr double kLotusSpire = 0.35;
inline constexpr double kLotusTipRound = 0.003;
inline constexpr double kMinEdgeSeconds = 0.0003;
inline constexpr float kLotusEdge = 0.6f;     ///< the Edge that is the lotus, exactly
inline constexpr double kSquareRise = 1.0e-3; ///< the square's side in u, before the floor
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
	const double e = std::clamp(static_cast<double>(edge), 0.0, 1.0);
	const double knee = static_cast<double>(kLotusEdge);
	if (e <= knee) {
		return round + (e / knee) * (lotus - round); // at the knee the very expression the old Edge 1 was
	}
	const double square = std::min(1.0, x / std::max(kSquareRise, sideMin));
	return lotus + ((e - knee) / (1.0 - knee)) * (square - lotus);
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
/// FILTER, THE SYNTH's MODEL: a resonant state-variable filter, Off, LP, BP or HP, at a static Cutoff (in Hz), that a
/// routed petal moves by Depth x shape octaves — Depth bipolar, kFilterDepthOctaves either way, positive opening it up
/// (the classic wub from a low Cutoff), negative closing it down; the overall Depth fader scales that movement, not the
/// static filter. hz = clamp(Cutoff x 2^(Depth x overall x shape), kFilterLowHz, 0.45 x the rate).
///   OFF (the default): bypassed, bit-exact, and no work. Any other Type filters always, petals or not: with no routed
///   rotor that is on it is a static filter at Cutoff.
///   LP and HP are the filter alone; BP is the band, unity at its centre (k x band).
/// Reso sets the Q (`shadeDampingOf`).
enum class FilterType : int { Off, LP, BP, HP, kCount };
inline constexpr const char* kFilterTypeNames[] = { "Off", "LP", "BP", "HP" };
inline constexpr double kShadeOpenHz = 18000.0;
inline constexpr double kFilterLowHz = 20.0;
inline constexpr double kFilterHzLog2Min = 4.321928094887363;  // 20 Hz
inline constexpr double kFilterHzLog2Max = 14.135709286104401; // 18 kHz
inline constexpr double kFilterHzLog2Default = 8.965784284662087; // 500 Hz
inline constexpr double kFilterDepthOctaves = 6.0;
inline constexpr double kFilterDepthDefault = 3.0;
[[nodiscard]] inline double filterCutoffHzOf(float log2Hz) noexcept {
	return std::exp2(std::clamp(static_cast<double>(log2Hz), kFilterHzLog2Min, kFilterHzLog2Max));
}
/// THE FILTER's FREQUENCY, `octaves` (Depth x overall x shape) from Cutoff, clamped from 20 Hz to below Nyquist.
[[nodiscard]] inline double filterHzOf(double cutoffHz, double octaves, double sampleRate) noexcept {
	return std::clamp(cutoffHz * std::exp2(octaves), kFilterLowHz, 0.45 * sampleRate);
}
/// THE SVF's DAMPING k = 1 / Q: Q from 0.6 at Reso 0 to 12 at 1, exponentially.
[[nodiscard]] inline double shadeDampingOf(float reso) noexcept {
	const double q = 0.6 * std::pow(20.0, std::clamp(static_cast<double>(reso), 0.0, 1.0));
	return 1.0 / q;
}


//--------------------------------------------------------------------------------------------------//
// SYMMETRY — each petal its own, so a rotor's petals can be told apart.                             //
//--------------------------------------------------------------------------------------------------//
//
// **A ZONE, AND EACH ZONE ITS OWN UNBOUNDED COORDINATE** (the house mode cell: Murmuration's Motion, Disperser's Twist).
// Behind the one number, triangles at golden rates (`symmetryOf`) set how much the petals differ; each petal j then takes
// its own place in that from golden sequences ((j+1)/phi^n: `petalTriangleOf`).
//   - WIDTH: each petal's width about the rotor's.   - EDGE: each petal's own Edge about the rotor's.
//   - PHASE: each petal pushed off its even place.   - TWIST: all three together (the meta zone), never repeating.
// AT 0 EVERY PETAL IS THE SAME AND EVENLY SPACED, exactly: the coordinate within kSymDeadZone of 0 is no difference.
enum class SymZone : int { Width, Edge, Phase, Asym, Twist, kCount };
inline constexpr const char* kSymZoneNames[] = { "Width", "Edge", "Phase", "Asym", "Twist" };
inline constexpr double kSymCoordMax = 8388608.0;
inline constexpr double kSymDeadZone = 1.0e-4;
inline constexpr double kSymFadeIn = 0.5;
inline constexpr double kSymWidthSpan = 0.8; ///< a petal's width at most 1 +- this x the rotor's
inline constexpr double kSymEdgeSpan = 1.0;  ///< a petal's Edge at most +- a half of this from the rotor's
inline constexpr double kSymPhaseSpan = 0.8; ///< a petal moved at most +- a half of this of its spacing
inline constexpr double kSymAsymSpan = 0.95; ///< the most-leaning petal's peak this far toward a side (of its half-width)
inline constexpr double kSymAsymSpread = 0.3; ///< each petal's lean within +- this of the ring's common lean
inline constexpr double kPhi = 1.618033988749895;
inline constexpr double kPhiPowHalf = 1.272019649514069;      // phi^0.5
inline constexpr double kPhiPowHalfDown = 0.7861513777574233; // phi^-0.5
inline constexpr double kPhiPowThreeHalves = 2.058171027271492; // phi^1.5
[[nodiscard]] inline double unitTriangle(double x) noexcept {
	const double f = x - std::floor(x);
	return 1.0 - std::fabs(2.0 * f - 1.0);
}
/// HOW MUCH A ROTOR's PETALS DIFFER in width, edge and place, each 0..1, at its zone and that zone's coordinate.
struct Symmetry {
	double width = 0.0;
	double edge = 0.0;
	double phase = 0.0;
	double asym = 0.0; ///< SIGNED, -1 .. 1: the ring's COMMON lean, every petal's (+ toward the trailing side: a swell; - a pluck)
};
/// THE COMMON LEAN AT A COORDINATE: exactly c over the first unit (0 at 0, full at +-1, its sign the coordinate's — one way
/// plucks, the other swells); past it golden triangles wander its amount and its sign, continuous at the unit, as the
/// house zones wander theirs. `rate` is the zone's own (Asym's phi^-0.5, Twist's phi^2), so the two never agree.
[[nodiscard]] inline double leanOf(double coord, double rate) noexcept {
	if (!std::isfinite(coord) || std::fabs(coord) < kSymDeadZone) {
		return 0.0;
	}
	const double a = std::fabs(coord);
	const double sign = coord < 0.0 ? -1.0 : 1.0;
	if (a <= 1.0) {
		return sign * a;
	}
	const double past = a - 1.0;
	const double turn = 1.0 - 2.0 * unitTriangle(0.5 * past * rate);        // 1 at the unit, through 0 to -1 and back
	const double depth = 0.6 + 0.4 * (1.0 - unitTriangle(past * rate * kPhi)); // 1 at the unit, wandering to 0.6
	return sign * turn * depth;
}
[[nodiscard]] inline Symmetry symmetryOf(int zone, double coord) noexcept {
	Symmetry s;
	if (!std::isfinite(coord) || std::fabs(coord) < kSymDeadZone) {
		return s;
	}
	const double fade = std::min(1.0, std::fabs(coord) / kSymFadeIn);
	const auto amount = [&](double rate, double offset) { return fade * (0.4 + 0.6 * unitTriangle(coord * rate + offset)); };
	switch (static_cast<SymZone>(zone)) {
	case SymZone::Width: s.width = amount(kPhiPowHalfDown, 0.25); break;
	case SymZone::Edge: s.edge = amount(kPhiPowHalfDown, 0.25); break;
	case SymZone::Phase: s.phase = amount(kPhiPowHalfDown, 0.25); break;
	case SymZone::Asym: s.asym = leanOf(coord, kPhiPowHalfDown); break;
	default:
		// TWIST: all four at once, each at its own golden rate, so turning it never comes back.
		s.width = amount(kPhiPowHalf, 0.1);
		s.edge = amount(kPhi, 0.3);
		s.phase = amount(kPhiPowThreeHalves, 0.7);
		s.asym = leanOf(coord, kPhi * kPhi);
		break;
	}
	return s;
}
/// PETAL j's POINT IN A GOLDEN SEQUENCE, (j + 1) / phi^power folded into a triangle: never two petals alike.
[[nodiscard]] inline double petalTriangleOf(int petal, int power) noexcept {
	return unitTriangle(static_cast<double>(petal + 1) / std::pow(kPhi, power));
}
/// ONE PETAL: its centre (0..1 of a turn, petal j's even place (j + 1/2) / Petals pushed by Phase), its width (the share
/// of its spacing it covers) and its Edge.
struct Petal {
	double centre = 0.0;
	double width = 0.5;
	float edge = 0.12f;
	double skew = 0.0; ///< Asym: where its peak sits across it, -1 (its leading side) .. 1 (its trailing side); 0 centred
};
[[nodiscard]] inline Petal petalOf(int petal, int petals, double width, float edge, const Symmetry& s) noexcept {
	const int n = std::max(1, petals);
	Petal p;
	p.centre = (static_cast<double>(petal) + 0.5 + kSymPhaseSpan * s.phase * (petalTriangleOf(petal, 4) - 0.5)) / n;
	p.width = std::clamp(width * (1.0 + kSymWidthSpan * s.width * (2.0 * petalTriangleOf(petal, 1) - 1.0)), kWidthMin, 1.0);
	p.edge = static_cast<float>(std::clamp(static_cast<double>(edge) + kSymEdgeSpan * s.edge * (petalTriangleOf(petal, 3) - 0.5), 0.0, 1.0));
	// ASYM: THE RING's COMMON LEAN, every petal's, varied per petal by +- kSymAsymSpread (power 5, whose sequence is none
	// of Width's (1), Edge's (3) or Phase's (4); not power 2, which is power 1's) — so no petal cancels while the lean is
	// not 0. Normalised over the ring, so its most-leaning petal reaches exactly kSymAsymSpan x |lean|.
	if (s.asym != 0.0) {
		const auto factor = [](int j) { return 1.0 + kSymAsymSpread * (2.0 * petalTriangleOf(j, 5) - 1.0); };
		double most = 0.0;
		for (int j = 0; j < n; ++j) {
			most = std::max(most, factor(j));
		}
		p.skew = kSymAsymSpan * std::clamp(s.asym, -1.0, 1.0) * factor(petal) / most;
	}
	return p;
}
/// ASYM — HOW FAR ACROSS A LEANING PETAL x IS: x from -1 (the side the reader meets first) to 1, the peak moved to x = k
/// (the skew), each side mapped onto the symmetric outline's 0..1 — [-1, k] stretched or squeezed onto its rise, [k, 1]
/// onto its fall — so the petal's width is unchanged and one side is steeper, the other longer. At k = 0 it is 1 - |x|
/// exactly. A sharp attack and a slow release (k < 0, a plucked chop) or a swell that cuts off (k > 0).
[[nodiscard]] inline double skewedAcrossOf(double x, double k) noexcept {
	const double xc = std::clamp(x, -1.0, 1.0);
	const double kc = std::clamp(k, -0.95, 0.95);
	if (kc == 0.0) {
		return 1.0 - std::fabs(xc);
	}
	return xc <= kc ? (xc + 1.0) / (kc + 1.0) : (1.0 - xc) / (1.0 - kc);
}
/// A ROTOR's WINDOW at its turn's fraction `turn`: the largest of its petals' outlines there. Petal j covers the turn
/// within its width x 1/Petals of its centre, its outline across that (`petalOutlineOf`), its steep parts floored at its
/// own pass rate (`passHz` passes a second for the whole ring).
/// THE RING AT A TURN: its window (the largest over its petals) and WHERE ACROSS that petal the turn is, 0 at its leading
/// side to 1 at its trailing (the petal giving the window; 0.5 between petals). `ringWindowOf` is its window.
struct RingRead {
	double window = 0.0;
	double across = 0.5;
};
[[nodiscard]] inline RingRead ringReadOf(double turn, int petals, const std::array<Petal, kPetalsMax>& ps, double passHz) noexcept {
	const int n = std::clamp(petals, kPetalsMin, kPetalsMax);
	RingRead best;
	bool found = false;
	for (int j = 0; j < n; ++j) {
		const Petal& p = ps[static_cast<size_t>(j)];
		const double signedD = ((turn - p.centre) - std::floor(turn - p.centre + 0.5)) * n; // in passes, - before its centre
		const double d = std::fabs(signedD);
		const double half = 0.5 * p.width;
		if (d >= half) {
			continue;
		}
		const double x = signedD / half; // -1 the leading side .. 1 the trailing
		double w = 0.0;
		if (p.skew == 0.0) {
			w = petalOutlineOf(1.0 - d / half, p.edge, sideFloorOf(p.width, passHz));
		}
		else {
			// LEANING: the side the reader is on, compressed or stretched about the moved peak, its own steep part floored.
			const double side = x <= p.skew ? 1.0 + p.skew : 1.0 - p.skew; // this side's share of the petal, of 2
			w = petalOutlineOf(skewedAcrossOf(x, p.skew), p.edge, sideFloorOf(p.width * side, passHz));
		}
		if (!found || w > best.window) {
			best = { w, 0.5 * (x + 1.0) };
			found = true;
		}
	}
	return best;
}
[[nodiscard]] inline double ringWindowOf(double turn, int petals, const std::array<Petal, kPetalsMax>& ps, double passHz) noexcept {
	return ringReadOf(turn, petals, ps, passHz).window;
}

//--------------------------------------------------------------------------------------------------//

//--------------------------------------------------------------------------------------------------//
// WHAT THE PETALS DO: the effects, one unit each, in series.                                       //
//--------------------------------------------------------------------------------------------------//

/// THE EFFECTS' FURTHER SETTINGS (all neutral at their defaults, today's sound to the bit):
///   REPEAT Decay d: repeat k (k = 1 the first after the live pass) is (1 - d)^k as loud. Pitch p semitones: the repeats
///   read the slice at 2^(p / 12) samples a sample, linearly interpolated (varispeed), and with Reverse backwards; each
///   such loop fades in and out over kRepeatSeamSeconds so its seam never clicks.
///   CRUSH Jitter j: each held sample's length is the rate's hold x (1 + j / 2 x (2r - 1)), r uniform from the Seed's
///   stream. Tone t: a one-pole lowpass at kShadeOpenHz x 2^(-kCrushToneOctaves (1 - t)) on the crushed sound, bypassed
///   at t = 1.
///   FILTER Drive v: under a petal the filter is fed tanh(g x) / g, g = 1 + kDriveGain v (unity for small signals).
///   Key: Cutoff x 2^((note - 60) / 12) while a note has been played.
///   GATE Smooth s: the dip's drive follows the window through a one-pole of time s x kGateSmoothSeconds. Invert: the
///   drive is 1 - window (cut between petals, open under them). Duck k: the dip's depth x (1 - k + k x wind), wind the
///   sound's own (`windOf`, to 1).
///   PAN Width w: the side signal x (1 - w x Depth x window) before the throw.
/// RETRIG AND PHASE: a rotor's effective angle is its turns plus an offset — Phase for rotor 1 and a free rotor, Ratio x
/// Phase for a clutched one — so Phase turns the whole pattern. A retrigger (a note, Retrig on) snaps rotor 1's and every
/// unlocked rotor's turns to 0 (a locked one follows rotor 1), so the angles land on Phase and Ratio x Phase. In the
/// Phase mode speeds carry on; in Restart every rotor's speed is set to exactly 0 on that sample too (a locked one
/// follows rotor 1's 0), and from the next it winds up by its own law from rest — a gust that arrived with the note lands
/// there, on the first sample from rest, rather than being lost to the stop. The jump is crossfaded over
/// kRetrigFadeSeconds: the old pattern runs on beneath the new, at the speed it had, and fades out, the windows and Spin
/// both, so no petal edge or output steps.
inline constexpr double kRetrigFadeSeconds = 0.003;
inline constexpr double kCrushToneOctaves = 8.0;
inline constexpr double kDriveGain = 9.0;
inline constexpr double kGateSmoothSeconds = 0.020;
[[nodiscard]] inline double repeatRateOf(float semitones) noexcept {
	return std::exp2(std::clamp(static_cast<double>(semitones), -12.0, 12.0) / 12.0);
}
[[nodiscard]] inline double crushToneHzOf(float tone) noexcept {
	return kShadeOpenHz * std::exp2(-kCrushToneOctaves * (1.0 - std::clamp(static_cast<double>(tone), 0.0, 1.0)));
}
[[nodiscard]] inline double driveOf(double x, float drive) noexcept {
	const double g = 1.0 + kDriveGain * std::clamp(static_cast<double>(drive), 0.0, 1.0);
	return std::tanh(g * x) / g;
}
[[nodiscard]] inline double keyedCutoffHzOf(double cutoffHz, bool key, int note) noexcept {
	return key && note >= 0 ? cutoffHz * std::exp2((static_cast<double>(note) - 60.0) / 12.0) : cutoffHz;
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

/// THE ROWS FILLED OUT — each neutral at its default, today's sound to the bit there:
///   REPEAT Stutter s: each repeat (1 - s / 2) times as long as the one before, a roll that ratchets faster: repeat k
///   reads the slice's first S_k = max(min(S, 2 seams), round(S (1 - s / 2)^k)) samples. At 0 every repeat is the slice.
///   CRUSH Fold f: before the bits, the sound driven by 1 + kFoldGain f a (a = Depth x window) and folded back into
///   +-1 (`foldOf`, a triangle fold: the identity inside +-1). Mix m: the crushed sound against the clean, clean +
///   m (crushed - clean); at 1, all crushed (today's).
///   FILTER Slope 24: a second stage in series of the same type, the first damped at Butterworth's (k = sqrt 2), Reso
///   on the second.
///   GATE Hold h: the dip held at its deepest for h x kGateHoldSeconds after it begins to lift, then let go no faster
///   than kMinEdgeSeconds a whole dip. Shape c: the drive raised to 2^(-2c) — up a fuller dip (deep sooner), down a
///   narrower one.
///   PAN Mode Sweep: not each pass thrown one way (Flip) but the sound swept across the petal, the leading side to the
///   trailing: p = Depth x Spread x (2 a - 1) x sqrt(window), a the petal's position across it (0 .. 1). Haas h: the
///   far ear (away from the throw) crossfaded toward itself kHaasSeconds x h ago, by Depth x window (x |2a - 1| in a
///   Sweep), so the side widens without its level changing; the delay glides to the knob over kHaasGlideSeconds.
inline constexpr double kFoldGain = 4.0;
inline constexpr double kGateHoldSeconds = 0.100;
inline constexpr double kHaasSeconds = 0.020;
inline constexpr double kHaasGlideSeconds = 0.050;
inline constexpr int kHaasLine = 8192; ///< per ear: kHaasSeconds at 384 kHz
inline constexpr const char* kSlopeNames[] = { "12 dB", "24 dB" };
inline constexpr const char* kPanModeNames[] = { "Flip", "Sweep", "Orbit" };
enum class PanMode : int { Flip, Sweep, Orbit };
/// ORBIT (Windmill's Circle, brought back): the sound goes round the head once a petal pass. Its azimuth is Spread x 2 pi x
/// (a - 1/2) across the petal (a = 0 its leading side, 1 its trailing: at full Spread a whole circle, left at a quarter,
/// right at three quarters), and its side is `orbitSideOf` = Depth x sqrt(window) x sin(azimuth), -1 left .. 1 right, 0
/// between petals. The far ear is kOrbitItdSeconds x |side| late (a real head's interaural delay, read fractionally from
/// the line Doppler reads, so Doppler's delay and this one add on that ear), 1 - kOrbitFarDip x |side| as loud, and
/// kOrbitShadowShare x |side| of the way into a one-pole at kOrbitShadowHz, the head's shadow.
inline constexpr double kOrbitItdSeconds = 0.00066;
inline constexpr double kOrbitFarDip = 0.5;
inline constexpr double kOrbitShadowShare = 0.8;
inline constexpr double kOrbitShadowHz = 2500.0;
[[nodiscard]] inline double orbitSideOf(double across, double window, double depth, float spread) noexcept {
	const double azimuth = 2.0 * std::numbers::pi * std::clamp(static_cast<double>(spread), 0.0, 1.0) * (std::clamp(across, 0.0, 1.0) - 0.5);
	return std::clamp(depth, 0.0, 1.0) * std::sqrt(std::clamp(window, 0.0, 1.0)) * std::sin(azimuth);
}
[[nodiscard]] inline double foldOf(double v) noexcept {
	const double u = 0.25 * (v + 1.0);
	return 1.0 - 4.0 * std::fabs(u - std::floor(u) - 0.5);
}
[[nodiscard]] inline int stutterSliceOf(int slice, int loop, float stutter, int seam) noexcept {
	if (stutter <= 0.0f || loop <= 0) {
		return slice;
	}
	const double r = 1.0 - 0.5 * std::clamp(static_cast<double>(stutter), 0.0, 1.0);
	const int shortest = std::min(slice, 2 * std::max(1, seam));
	return std::max(shortest, static_cast<int>(std::lround(static_cast<double>(slice) * std::pow(r, loop))));
}
[[nodiscard]] inline double gateShapedOf(double drive, float shape) noexcept {
	if (shape == 0.0f) {
		return drive;
	}
	return std::pow(std::clamp(drive, 0.0, 1.0), std::exp2(-2.0 * std::clamp(static_cast<double>(shape), -1.0, 1.0)));
}
[[nodiscard]] inline double sweepThrowOf(double across, double window, double depth, float spread) noexcept {
	return std::clamp(depth, 0.0, 1.0) * std::clamp(static_cast<double>(spread), 0.0, 1.0) * (2.0 * std::clamp(across, 0.0, 1.0) - 1.0)
	       * std::sqrt(std::clamp(window, 0.0, 1.0));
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

/// KEYS THAT NO LONGER NAME A CONTROL, never to be reused: a patch holding one loads, the value dropped with its reason.
inline constexpr device::RetiredKey kRetiredKeys[] = {
	{ "pinwheel_filter_env", "2026-12-26", "the Filter's Env, Cutoff following the sound's level; dropped, the Filter row tightened in its place" },
	{ "pinwheel_crown_ratio", "2026-12-26",
	  "replaced by numerator/denominator (pinwheel_crown_num, pinwheel_crown_den); a retired key carries into one "
	  "successor only, so its value is dropped (nothing had shipped)" },
};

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
	.retiredKeys = kRetiredKeys,
	// NO PRE OR POST SITE: its Post-FX lane IS its post (SKLITTER's and Resonate's rule for a container whose lane runs on
	// its own sound), so a second POST site beside it would be the same place twice.
	.siteLanes = device::Traits::SiteLanes::None,
	// THE SIX OUTPUTS AS TWO ROWS OF THREE equal cells, each printing its short name (1, 2, 3 above Crown, Spin, Speed).
	// Six to a row leaves a cell narrower than "Crown" and "Speed" on a card of the lane's own width, and narrower than
	// the arrow itself on a narrow lane, where no chip was laid out at all.
	.outputGridColumns = 3,
};

/// A ROTOR's OWN ROTOR CONTROLS (Mass .. Steps), its petals (Petals, Width, Edge) and its Symmetry. GATE is a gate for
/// its own law's rows (none now: rotors 2 and 3 grey them at Clutch 100%, the knob on the same face, rather than hide).
#define PINWHEEL_ROTOR_BODY(N, GATE, MASK, defPetals, defWidth, defEdge)                                              \
	{.key = "pinwheel_r" #N "_mass", .name = "Pinwheel " #N " Mass",                                                 \
	 .min = kMassLog2Min, .max = kMassLog2Max, .def = kMassLog2Default, .stepped = false,                           \
	 .unit = fx::ParamUnit::LogSeconds, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,           \
	 .tooltip = "How heavy rotor " #N " is: how long it takes to spin up and to coast down, and with its governor to " \
	            "slide from one rate to the next", .gateControl = GATE, .gateMask = MASK, .shortName = "Mass"},     \
	{.key = "pinwheel_r" #N "_drag", .name = "Pinwheel " #N " Drag",                                                 \
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},             \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                             \
	 .tooltip = "How fast rotor " #N "'s turning dies when the wind drops — read as how long it coasts from its Top " \
	            "to a stop at its Mass", .gateControl = GATE, .gateMask = MASK, .shortName = "Drag"},               \
	{.key = "pinwheel_r" #N "_top", .name = "Pinwheel " #N " Top",                                                   \
	 .min = kTopRateMin, .max = kTopRateMax, .def = kTopRateDefault, .stepped = false,                              \
	 .unit = fx::ParamUnit::Number, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,               \
	 .tooltip = "The fastest rotor " #N " turns — what a full wind spins it to — on the song's grid, a turn every 1/1 " \
	            "to 1/32, then on into Hz for an audio-rate buzz", .gateControl = GATE, .gateMask = MASK,          \
	 .shortName = "Top"},                                                                                            \
	{.key = "pinwheel_r" #N "_track", .name = "Pinwheel " #N " Track",                                               \
	 .min = 0.0, .max = 2.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kTrackNames,      \
	 .modulatable = false, .offsetsMayLeaveRange = false,                                                            \
	 .tooltip = "Rotor " #N "'s Top follows a pitch: Note, the note played into this lane; Pitch, the pitch heard in " \
	            "the sound (the crown's ear). Middle C plays Top itself",                                             \
	 .gateControl = GATE, .gateMask = MASK, .shortName = "Track"},                                                   \
	{.key = "pinwheel_r" #N "_drive", .name = "Pinwheel " #N " Drive",                                               \
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,      \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                             \
	 .tooltip = "Drives rotor " #N " at its Top whatever the wind does — it spins up and coasts down over its Mass "   \
	            "and Drag, and with Steps holds Top's own rung on the grid: a steady chop on any sound, even a quiet "  \
	            "or sustained one. Brake still wins", .gateControl = GATE, .gateMask = MASK, .shortName = "Drive"},  \
	{.key = "pinwheel_r" #N "_governor", .name = "Pinwheel " #N " Governor",                                         \
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},             \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                             \
	 .tooltip = "Holds rotor " #N " to the song's grid: at 0 the wind alone decides; raised, it is pulled toward a "  \
	            "turn every Clock step; at the top locked to it", .gateControl = GATE, .gateMask = MASK,           \
	 .shortName = "Governor"},                                                                                       \
	{.key = "pinwheel_r" #N "_steps", .name = "Pinwheel " #N " Steps",                                               \
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kStepsNames,      \
	 .modulatable = false, .offsetsMayLeaveRange = false,                                                            \
	 .tooltip = "Governor or Steps: the governor holds rotor " #N " to the one Clock rate; Steps, to a ladder of grid " \
	            "rates — a turn every 1/1 up to 1/32, as far as its Top — the rung the wind would spin it to. Heard " \
	            "with its Governor up", .gateControl = GATE, .gateMask = MASK, .shortName = "Steps"},             \
	{.key = "pinwheel_r" #N "_petals", .name = "Pinwheel " #N " Petals",                                             \
	 .min = static_cast<double>(kPetalsMin), .max = static_cast<double>(kPetalsMax), .def = (defPetals), .stepped = true, \
	 .unit = fx::ParamUnit::Number, .names = {}, .modulatable = false, .offsetsMayLeaveRange = false,               \
	 .tooltip = "How many petals rotor " #N " has, evenly round it: each turn, this many passes. For triplets, use 3 " \
	            "or 6 petals: on a 1/4 turn, 3 chop eighth triplets and 6 sixteenth triplets", .shortName = "Petals"}, \
	{.key = "pinwheel_r" #N "_width", .name = "Pinwheel " #N " Width",                                               \
	 .min = 0.0, .max = 1.0, .def = (defWidth), .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},      \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                             \
	 .tooltip = "How wide rotor " #N "'s petals are: narrow, a short tick each pass; wide, it nearly closes the gap to " \
	            "the next. Drag its ring on the picture: outward is wider", .shortName = "Width"},                  \
	{.key = "pinwheel_r" #N "_outline", .name = "Pinwheel " #N " Edge",                                              \
	 .min = 0.0, .max = 1.0, .def = (defEdge), .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},       \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                             \
	 .tooltip = "Rotor " #N "'s petal outline, and the chop is its shape: at the bottom round, a smooth swell; at "   \
	            "60% a lotus, sides that bow out then curve in to a sharp point — a hard stab; at the top a square, "  \
	            "a hard gate with a flat top. Never a click",                                                       \
	 .shortName = "Edge"},                                                                                           \
	{.key = "pinwheel_r" #N "_sym", .name = "Pinwheel " #N " Symmetry",                                              \
	 .min = 0.0, .max = static_cast<double>(static_cast<int>(SymZone::kCount) - 1), .def = 0.0, .stepped = true,   \
	 .unit = fx::ParamUnit::Choice, .names = kSymZoneNames, .modulatable = false, .offsetsMayLeaveRange = false,   \
	 .tooltip = "How rotor " #N "'s petals differ from each other: Width, Edge, Phase (how far each is pushed off "  \
	            "its even place), Asym (how they lean) or Twist, all four — each zone its own coordinate; at 0 "   \
	            "every petal is alike",                                                                             \
	 .shortName = "Symmetry", .modeCell = true},                                                                     \
	{.key = "pinwheel_r" #N "_sym_width", .name = "Pinwheel " #N " Symmetry Width",                                  \
	 .min = -kSymCoordMax, .max = kSymCoordMax, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Number,        \
	 .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,                                                \
	 .tooltip = "Width: each petal's own width about the rotor's; 0 all alike, turning it walks through ever new sets", \
	 .zones = 0, .modSpan = 1.0, .gateControl = rotorControl(N - 1, RField::SymZone),                               \
	 .gateMask = (1u << static_cast<unsigned>(SymZone::Width)), .shortName = "Width"},                              \
	{.key = "pinwheel_r" #N "_sym_edge", .name = "Pinwheel " #N " Symmetry Edge",                                    \
	 .min = -kSymCoordMax, .max = kSymCoordMax, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Number,        \
	 .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,                                                \
	 .tooltip = "Edge: each petal's own outline about the rotor's Edge; 0 all alike",                                \
	 .zones = 0, .modSpan = 1.0, .gateControl = rotorControl(N - 1, RField::SymZone),                               \
	 .gateMask = (1u << static_cast<unsigned>(SymZone::Edge)), .shortName = "Edge"},                                \
	{.key = "pinwheel_r" #N "_sym_phase", .name = "Pinwheel " #N " Symmetry Phase",                                  \
	 .min = -kSymCoordMax, .max = kSymCoordMax, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Number,        \
	 .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,                                                \
	 .tooltip = "Phase: each petal pushed off its even place round the ring; 0 evenly spaced",                       \
	 .zones = 0, .modSpan = 1.0, .gateControl = rotorControl(N - 1, RField::SymZone),                               \
	 .gateMask = (1u << static_cast<unsigned>(SymZone::Phase)), .shortName = "Phase"},                              \
	{.key = "pinwheel_r" #N "_sym_asym", .name = "Pinwheel " #N " Symmetry Asym",                                    \
	 .min = -kSymCoordMax, .max = kSymCoordMax, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Number,        \
	 .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,                                                \
	 .tooltip = "Asym: the whole ring leans one way — up from 0 a swell that cuts off, down a sharp attack and a slow " \
	            "release (a pluck); each petal a little its own; 0 all symmetric", .zones = 0, .modSpan = 1.0, .gateControl = rotorControl(N - 1, RField::SymZone),   \
	 .gateMask = (1u << static_cast<unsigned>(SymZone::Asym)), .shortName = "Asym"},                                \
	{.key = "pinwheel_r" #N "_sym_twist", .name = "Pinwheel " #N " Symmetry Twist",                                  \
	 .min = -kSymCoordMax, .max = kSymCoordMax, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Number,        \
	 .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,                                                \
	 .tooltip = "Twist: width, outline, place and lean together, at golden rates, so it never comes back; 0 alike",  \
	 .zones = 0, .modSpan = 1.0, .gateControl = rotorControl(N - 1, RField::SymZone),                               \
	 .gateMask = (1u << static_cast<unsigned>(SymZone::Twist)), .shortName = "Twist"},                              \
	{.key = "pinwheel_r" #N "_spread", .name = "Pinwheel " #N " Spread",                                             \
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},             \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                             \
	 .tooltip = "The petals across the ears: the right ear's a share of a petal later — 0 both alike, 50% between the " \
	            "left's (the chops alternate), 100% a whole petal on", .shortName = "Spread"}

#define PINWHEEL_ON(N, defOn)                                                                                        \
	{.key = "pinwheel_r" #N "_on", .name = "Pinwheel " #N " On",                                                     \
	 .min = 0.0, .max = 1.0, .def = (defOn), .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,  \
	 .modulatable = false, .offsetsMayLeaveRange = false,                                                            \
	 .tooltip = "Rotor " #N "'s petals on or off: off, they drive no effect and cost nothing (the rotor still turns)", \
	 .shortName = #N}

#define PINWHEEL_GEAR(N)                                                                                             \
	{.key = "pinwheel_r" #N "_clutch", .name = "Pinwheel " #N " Clutch",                                             \
	 .min = 0.0, .max = 1.0, .def = 1.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},             \
	 .modulatable = true, .offsetsMayLeaveRange = false,                                                             \
	 .tooltip = "How firmly rotor " #N " is clutched to rotor 1: at the top locked to Ratio x rotor 1, on the grid "  \
	            "with it; at the bottom free, on its own Mass, Drag, Top and governor; between, it slips — a heavy "   \
	            "rotor on a light clutch lags and catches up slowly", .shortName = "Clutch"},                        \
	{.key = "pinwheel_r" #N "_ratio", .name = "Pinwheel " #N " Ratio",                                               \
	 .min = 0.0, .max = static_cast<double>(kRatios.size()) - 1.0, .def = static_cast<double>(kRatioOne),           \
	 .stepped = true, .unit = fx::ParamUnit::Choice, .names = kRatioNames, .modulatable = false,                    \
	 .offsetsMayLeaveRange = false,                                                                                  \
	 .tooltip = "How many turns rotor " #N " is clutched to make a turn of rotor 1: 1/4 to 4. Whole ratios stay on the " \
	            "grid. Heard with the Clutch up", .shortName = "Ratio"}

#define PINWHEEL_ROUTE(KEY, NAME, WHAT, defR1)                                                                       \
	{.key = "pinwheel_" KEY "_r1", .name = "Pinwheel " NAME " R1",                                                   \
	 .min = 0.0, .max = 1.0, .def = (defR1), .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,  \
	 .modulatable = false, .offsetsMayLeaveRange = false, .tooltip = "Rotor 1's petals drive " WHAT, .shortName = "R1"}, \
	{.key = "pinwheel_" KEY "_r2", .name = "Pinwheel " NAME " R2",                                                   \
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,      \
	 .modulatable = false, .offsetsMayLeaveRange = false, .tooltip = "Rotor 2's petals drive " WHAT, .shortName = "R2"}, \
	{.key = "pinwheel_" KEY "_r3", .name = "Pinwheel " NAME " R3",                                                   \
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,      \
	 .modulatable = false, .offsetsMayLeaveRange = false, .tooltip = "Rotor 3's petals drive " WHAT, .shortName = "R3"}

#define PINWHEEL_DEPTH(KEY, NAME, WHAT, DEF)                                                                         \
	{.key = "pinwheel_" KEY "_depth", .name = "Pinwheel " NAME " Depth",                                             \
	 .min = 0.0, .max = 1.0, .def = (DEF), .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},           \
	 .modulatable = true, .offsetsMayLeaveRange = false, .tooltip = WHAT, .shortName = "Depth"}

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
	 .tooltip = "A gust every Clock step, on the song's grid, sound or no sound — the rotors turn on silence too",
	 .shortName = "Clock"},
	{.key = "pinwheel_notes", .name = "Pinwheel Notes",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "A gust on every note played into this lane, on the note's own sample", .shortName = "Notes"},
	{.key = "pinwheel_rate", .name = "Pinwheel Rate",
	 .min = 0.0, .max = static_cast<double>(device::kDivisionCount) - 1.0, .def = static_cast<double>(kDefaultRate),
	 .stepped = true, .unit = fx::ParamUnit::Choice, .names = device::kDivisionNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The Clock: a step of the song's grid — how often the Clock feed gusts, and the rate a governor holds its "
	            "rotor to (a turn a step)", .shortName = "Clock"},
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
	{.key = "pinwheel_depth", .name = "Pinwheel Depth",
	 .min = 0.0, .max = 1.0, .def = 1.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How hard the petals act: every effect's Depth, scaled. Wind is how hard it pushes; this, how hard it cuts",
	 .shortName = "Depth"},
	{.key = "pinwheel_brake", .name = "Pinwheel Brake",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "While on, every rotor brakes to a stop, whatever the wind or Drive does", .shortName = "Brake"},
	{.key = "pinwheel_brake_time", .name = "Pinwheel Brake Time",
	 .min = kBrakeLog2Min, .max = kBrakeLog2Max, .def = kBrakeLog2Default, .stepped = false,
	 .unit = fx::ParamUnit::Number, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How hard the Brake stops the rotors: the time it takes to stop one from its Top, from a near-instant "
	            "10 ms to a long 4 s wind-down. A heavier rotor takes a little longer", .shortName = "Stop"},
	{.key = "pinwheel_retrig", .name = "Pinwheel Retrig",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "On: every note played into the lane snaps the rotors back to Phase, so the pattern starts on the note — "
	            "rotor 1 at Phase, a clutched rotor at Ratio x Phase, a free one at Phase. Mode says whether their speeds carry on. The "
	            "Trig pad stays a gust", .shortName = "Retrig"},
	{.key = "pinwheel_retrig_mode", .name = "Pinwheel Retrig Mode",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kRetrigModeNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "What a retrigger resets. Phase: the angles snap back and the rotors keep their speed. Restart: the "
	            "angles snap back and every rotor stops dead, so each note winds the pattern up from rest over its "
	            "Mass, the wind, Drive and the Governor", .shortName = "Mode"},
	{.key = "pinwheel_phase", .name = "Pinwheel Phase",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Number, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Where a retrigger lands, 0 to 360 degrees of a turn — and, whether or not Retrig is on, how far the "
	            "whole pattern is turned", .shortName = "Phase"},
	{.key = "pinwheel_crown_on", .name = "Pinwheel Crown On",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "The crown: a ring of fine petals spinning at the sound's own pitch x Ratio, so the sound shimmers in "
	            "step with its note — and fades when no clear pitch is heard", .shortName = "Crown"},
	{.key = "pinwheel_crown_num", .name = "Pinwheel Crown Numerator",
	 .min = 1.0, .max = kCrownRatioMax, .def = 1.0, .stepped = true, .unit = fx::ParamUnit::Number, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "The crown turns this many times for every Denominator cycles of the pitch heard: 2 over 1 an octave up, "
	            "3 over 2 a fifth up. A rotor tracking Pitch follows it too. Where the crown would turn past the top of "
	            "hearing it fades to the dry sound",
	 .shortName = "Num"},
	{.key = "pinwheel_crown_den", .name = "Pinwheel Crown Denominator",
	 .min = 1.0, .max = kCrownRatioMax, .def = 1.0, .stepped = true, .unit = fx::ParamUnit::Number, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "The pitch's cycles for each Numerator turns of the crown: 1 over 2 an octave down, 2 over 3 a fifth down",
	 .shortName = "Den"},
	{.key = "pinwheel_crown_glide", .name = "Pinwheel Crown Glide",
	 .min = kCrownGlideLog2Min, .max = kCrownGlideLog2Max, .def = kCrownGlideLog2Min, .stepped = false,
	 .unit = fx::ParamUnit::LogSeconds, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How the heard pitch moves to a new note: off, at once; up, a slide that long, so the crown and a rotor "
	            "tracking Pitch glide between notes", .shortName = "Glide"},
	{.key = "pinwheel_crown_depth", .name = "Pinwheel Crown Depth",
	 .min = 0.0, .max = 1.0, .def = kCrownDepthDefault, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How deep the crown rings the sound: at 0 none; at a half a full tremolo at the pitch; at the top a true "
	            "ring modulation, the note itself gone and only its shimmering sidebands left", .shortName = "Depth"},
	PINWHEEL_ON(1, 1.0),
	PINWHEEL_ROTOR_BODY(1, -1, 0u, 4.0, 0.5, 0.12),
	PINWHEEL_ON(2, 0.0),
	PINWHEEL_GEAR(2),
	PINWHEEL_ROTOR_BODY(2, -1, 0u, 4.0, 0.5, 0.0),
	PINWHEEL_ON(3, 0.0),
	PINWHEEL_GEAR(3),
	PINWHEEL_ROTOR_BODY(3, -1, 0u, 4.0, 0.25, 0.6),
	PINWHEEL_DEPTH("repeat", "Repeat", "Repeat: how much of each petal's roll is heard against the live sound", 1.0),
	{.key = "pinwheel_repeat_slice", .name = "Pinwheel Repeat Slice",
	 .min = 0.0, .max = static_cast<double>(kSliceBeats.size()) - 1.0, .def = static_cast<double>(kSliceDefault),
	 .stepped = true, .unit = fx::ParamUnit::Choice, .names = kSliceNames, .modulatable = false,
	 .offsetsMayLeaveRange = false, .tooltip = "Repeat: how long the slice each petal rolls is, on the song's grid",
	 .shortName = "Slice"},
	{.key = "pinwheel_repeat_decay", .name = "Pinwheel Repeat Decay",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Repeat: each repeat quieter than the one before — at 0 every repeat as loud as the slice, at the top "
	            "only the first", .shortName = "Decay"},
	{.key = "pinwheel_repeat_pitch", .name = "Pinwheel Repeat Pitch",
	 .min = -12.0, .max = 12.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Number, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Repeat: the repeats transposed, in semitones, by varispeed — up faster and higher, down slower and "
	            "lower; the first pass is always the live sound", .shortName = "Pitch"},
	{.key = "pinwheel_repeat_reverse", .name = "Pinwheel Repeat Reverse",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Repeat: the repeats played backwards (the first pass is the live sound)", .shortName = "Rev"},
	{.key = "pinwheel_repeat_stutter", .name = "Pinwheel Repeat Stutter",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Repeat: each repeat shorter than the one before — a roll that ratchets faster; at 0 every repeat the "
	            "whole slice", .shortName = "Stutter"},
	PINWHEEL_ROUTE("repeat", "Repeat", "Repeat: each petal catches a slice of the clean sound and rolls it", 0.0),
	PINWHEEL_DEPTH("crush", "Crush", "Crush: how far a petal takes the bits and the rate away", 1.0),
	{.key = "pinwheel_crush_balance", .name = "Pinwheel Crush Bits Rate",
	 .min = 0.0, .max = 1.0, .def = 0.5, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Crush: fewer bits at the bottom, a lower rate at the top, both at a half", .shortName = "Bits/Rate"},
	{.key = "pinwheel_crush_jitter", .name = "Pinwheel Crush Jitter",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Crush: the lower rate wobbles — each held sample up to half again longer or shorter", .shortName = "Jitter"},
	{.key = "pinwheel_crush_tone", .name = "Pinwheel Crush Tone",
	 .min = 0.0, .max = 1.0, .def = 1.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Crush: a lowpass after the crush, to soften its edge — open at the top", .shortName = "Tone"},
	{.key = "pinwheel_crush_fold", .name = "Pinwheel Crush Fold",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Crush: the sound driven up and folded back on itself under a petal — a bright, hollow edge; at 0 no fold",
	 .shortName = "Fold"},
	{.key = "pinwheel_crush_mix", .name = "Pinwheel Crush Mix",
	 .min = 0.0, .max = 1.0, .def = 1.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Crush: the crushed sound against the clean one under a petal — at the top all crushed", .shortName = "Mix"},
	PINWHEEL_ROUTE("crush", "Crush", "Crush: fewer bits and a lower rate as each petal passes", 0.0),
	{.key = "pinwheel_filter_octaves", .name = "Pinwheel Filter Depth",
	 .min = -kFilterDepthOctaves, .max = kFilterDepthOctaves, .def = kFilterDepthDefault, .stepped = false,
	 .unit = fx::ParamUnit::Number, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Filter: how far a full petal moves the cutoff from Cutoff, in octaves — up opens it (the wub from a low "
	            "Cutoff), down closes it; at 0 the petals leave it where it is", .shortName = "Depth"},
	{.key = "pinwheel_filter_type", .name = "Pinwheel Filter Type",
	 .min = 0.0, .max = 3.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kFilterTypeNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Filter: Off, or a lowpass, bandpass or highpass at Cutoff — on all the time, the petals moving it by Depth",
	 .shortName = "Type"},
	{.key = "pinwheel_filter_freq", .name = "Pinwheel Filter Cutoff",
	 .min = kFilterHzLog2Min, .max = kFilterHzLog2Max, .def = kFilterHzLog2Default, .stepped = false,
	 .unit = fx::ParamUnit::Number, .names = {}, .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Filter: the filter's frequency, 20 Hz to 18 kHz — where it sits between petals, and where each petal moves "
	            "it from", .shortName = "Cutoff"},
	{.key = "pinwheel_filter_reso", .name = "Pinwheel Filter Reso",
	 .min = 0.0, .max = 1.0, .def = 0.3, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false, .tooltip = "Filter: the resonance at the filter's frequency — the wub",
	 .shortName = "Reso"},
	{.key = "pinwheel_filter_drive", .name = "Pinwheel Filter Drive",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Filter: saturation into the filter — grit under the wub", .shortName = "Drive"},
	{.key = "pinwheel_filter_key", .name = "Pinwheel Filter Key",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Filter: Cutoff follows the note played into this lane — middle C plays Cutoff itself", .shortName = "Key"},
	{.key = "pinwheel_filter_slope", .name = "Pinwheel Filter Slope",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kSlopeNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Filter: 12 dB an octave, or 24 (two stages, Reso on the second)", .shortName = "Slope"},
	PINWHEEL_ROUTE("filter", "Filter", "Filter: a resonant filter swept toward Cutoff as each petal passes", 0.0),
	PINWHEEL_DEPTH("gate", "Gate", "Gate: how far down a petal cuts the sound — all the way to silence at the top, -6 dB at a half", 0.7),
	{.key = "pinwheel_gate_invert", .name = "Pinwheel Gate Invert",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kOffOnNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Gate: the petal opens instead of closing — the sound cut between petals and let through by each",
	 .shortName = "Inv"},
	{.key = "pinwheel_gate_smooth", .name = "Pinwheel Gate Smooth",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Gate: an extra attack and release on the dip, up to 20 ms, beyond what Edge gives", .shortName = "Smooth"},
	{.key = "pinwheel_gate_duck", .name = "Pinwheel Gate Duck",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Gate: the dip follows the sound's level — the louder, the deeper; quiet passages barely dip",
	 .shortName = "Duck"},
	{.key = "pinwheel_gate_hold", .name = "Pinwheel Gate Hold",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Gate: each dip held at its deepest a little longer before it lifts, up to 100 ms", .shortName = "Hold"},
	{.key = "pinwheel_gate_shape", .name = "Pinwheel Gate Shape",
	 .min = -1.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Gate: the dip's curve — up fuller (deep sooner, a wider cut), down narrower (only the petal's peak); "
	            "0 the petal's own", .shortName = "Shape"},
	PINWHEEL_ROUTE("gate", "Gate", "Gate: the level dipping as each petal passes", 1.0),
	PINWHEEL_DEPTH("pan", "Pan", "Pan: how far a petal throws the sound to one side, each pass the other way", 0.7),
	{.key = "pinwheel_pan_spread", .name = "Pinwheel Pan Spread",
	 .min = 0.0, .max = 1.0, .def = 1.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Pan: how far a petal's full throw goes, from the centre to all one side", .shortName = "Spread"},
	{.key = "pinwheel_pan_width", .name = "Pinwheel Pan Width",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "Pan: the stereo width narrows as each petal covers — to mono at the top", .shortName = "Width"},
	{.key = "pinwheel_pan_mode", .name = "Pinwheel Pan Mode",
	 .min = 0.0, .max = 2.0, .def = 0.0, .stepped = true, .unit = fx::ParamUnit::Choice, .names = kPanModeNames,
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Pan: Flip throws each pass to one side, the next the other; Sweep carries the sound across the field as "
	            "each petal passes; Orbit takes it round your head, the far ear later and duller", .shortName = "Mode"},
	{.key = "pinwheel_pan_haas", .name = "Pinwheel Pan Haas",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = false, .offsetsMayLeaveRange = false,
	 .tooltip = "Pan: the far ear a few ms late under a petal (up to 20 ms) — width without a change of level", .shortName = "Haas"},
	PINWHEEL_ROUTE("pan", "Pan", "Pan: the sound thrown across the field as each petal passes", 0.0),
	{.key = "pinwheel_doppler", .name = "Pinwheel Doppler",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "How far the tips bend the pitch as they come toward you and swing away, on rotor 1's turn",
	 .shortName = "Doppler"},
	{.key = "pinwheel_air", .name = "Pinwheel Air",
	 .min = 0.0, .max = 1.0, .def = 0.0, .stepped = false, .unit = fx::ParamUnit::Percent, .names = {},
	 .modulatable = true, .offsetsMayLeaveRange = false,
	 .tooltip = "A breath of air on each petal's leading edge, every rotor on, as loud as the sound's wind (a breeze "
	            "alone makes none)", .shortName = "Air"},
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
#undef PINWHEEL_ROTOR_BODY
#undef PINWHEEL_ON
#undef PINWHEEL_GEAR
#undef PINWHEEL_ROUTE
#undef PINWHEEL_DEPTH

static_assert(std::size(kParamDescs) == static_cast<size_t>(Param::kCount));

//--------------------------------------------------------------------------------------------------//
// WHAT A PATCH STORES — the settings only.                                                            //
//--------------------------------------------------------------------------------------------------//

struct RotorSettings {
	bool on = false;
	float clutch = 1.0f; ///< rotors 2 and 3: 1 locked to rotor 1 x Ratio, 0 free (rotor 1: unused)
	int ratio = kRatioOne;
	float mass = static_cast<float>(kMassLog2Default);
	float drag = 0.5f;
	float topRate = static_cast<float>(kTopRateDefault);
	int track = 0; ///< `Track`: 0 Off, 1 the played note, 2 the sound's pitch
	bool drive = false; ///< motored to its Top whatever the wind does
	float governor = 0.0f;
	bool steps = false;
	int petals = 4;
	float width = 0.5f;
	float edge = 0.12f;
	int symZone = 0;
	std::array<float, static_cast<size_t>(SymZone::kCount)> sym {}; ///< each zone's own coordinate
	float spread = 0.0f; ///< the right ear's petals this share of a petal on (0 .. 1)

	friend bool operator==(const RotorSettings&, const RotorSettings&) = default;
};

struct EffectSettings {
	float depth = 0.0f;
	std::array<float, kEffectSettings> v {}; ///< its settings, by `kEffectParams`' order (`set::`)
	std::array<bool, kRotors> route {};

	friend bool operator==(const EffectSettings&, const EffectSettings&) = default;
};

/// EACH ROTOR's AND EACH EFFECT's DEFAULTS, their declarations'.
[[nodiscard]] RotorSettings rotorDefaults(int rotor);
[[nodiscard]] EffectSettings effectDefaults(Effect effect);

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
	float depth = 1.0f;
	bool brake = false;
	float brakeTime = static_cast<float>(kBrakeLog2Default);
	bool retrig = false;
	int retrigMode = static_cast<int>(RetrigMode::Phase);
	float phase = 0.0f;
	bool crownOn = false;
	int crownNum = 1; ///< the crown's ratio is crownNum / crownDen (`crownRatioOf`)
	int crownDen = 1;
	float crownDepth = static_cast<float>(kCrownDepthDefault);
	float crownGlide = static_cast<float>(kCrownGlideLog2Min); ///< off
	std::array<RotorSettings, kRotors> rotors { rotorDefaults(0), rotorDefaults(1), rotorDefaults(2) };
	std::array<EffectSettings, kEffects> effects { effectDefaults(Effect::Repeat), effectDefaults(Effect::Crush),
		                                           effectDefaults(Effect::Filter), effectDefaults(Effect::Gate),
		                                           effectDefaults(Effect::Pan) };
	float doppler = 0.0f;
	float air = 0.0f;
	float hpWet = static_cast<float>(fx::kWetHighpassLog2Min);
	bool subThru = false;
	float mix = 0.5f;
	bool dub = false;
	int seed = 1;

	[[nodiscard]] const EffectSettings& effect(Effect e) const noexcept { return effects[static_cast<size_t>(e)]; }

	friend bool operator==(const Settings&, const Settings&) = default;
};

/// WHETHER ANYTHING HEARS A NOTE: the Notes feed, Retrig, a rotor's Track, or the Filter's Key.
[[nodiscard]] inline bool listensToNotes(const Settings& t) noexcept {
	const auto note = [&](int k) { return t.rotors[static_cast<size_t>(k)].track == static_cast<int>(Track::Note); };
	return t.feedNotes || t.retrig || note(0) || note(1) || note(2)
	       || t.effect(Effect::Filter).v[set::kKey] >= 0.5f;
}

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

/// THE TURNING AS MODULATION, by index into `kOutputs`: each rotor's petal window (0..1, 1 at a petal's point); rotor
/// 1's angle as a sine (-1..1, a cycle a turn) and its speed over its Top (0..1). Each hands the host every sample of its
/// tick (`ModOps::renderWindow`).
enum class Out : size_t { Rotor1, Rotor2, Rotor3, Crown, Spin, Speed, kCount };
/// EACH ROTOR's COLOUR, the mock's --spin1..3 (a device file cannot read the UI's tokens: test_rack_editor holds these
/// to `tokens::kSpin1..3`), worn by its output chip.
inline constexpr std::array<uint32_t, kRotors> kRotorHues { 0xffE8483Fu, 0xffF2933Au, 0xff39FF6Eu };
/// THE CROWN's COLOUR, the mock's --spin-crown (violet; `tokens::kSpinCrown`).
inline constexpr uint32_t kCrownHue = 0xffA070FFu;
inline constexpr device::SourceDesc kOutputs[] = {
	// EACH ROTOR's WINDOW IS AN EAR PAIR WHILE ITS SPREAD IS NOT 0 (the right ear's petals Spread x a petal on); mono, and free,
	// at 0.
	{ .key = "pinwheel_rotor1", .name = "Pinwheel 1", .bipolar = false, .perVoice = false,
	  .pairWhile = rotorControl(0, RField::Spread), .shortName = "1", .hue = kRotorHues[0] },
	{ .key = "pinwheel_rotor2", .name = "Pinwheel 2", .bipolar = false, .perVoice = false,
	  .pairWhile = rotorControl(1, RField::Spread), .shortName = "2", .hue = kRotorHues[1] },
	{ .key = "pinwheel_rotor3", .name = "Pinwheel 3", .bipolar = false, .perVoice = false,
	  .pairWhile = rotorControl(2, RField::Spread), .shortName = "3", .hue = kRotorHues[2] },
	{ .key = "pinwheel_crown", .name = "Pinwheel Crown", .bipolar = false, .perVoice = false, .shortName = "Crown", .hue = kCrownHue },
	{ .key = "pinwheel_spin", .name = "Pinwheel Spin", .bipolar = true, .perVoice = false, .shortName = "Spin" },
	{ .key = "pinwheel_speed", .name = "Pinwheel Speed", .bipolar = false, .perVoice = false, .shortName = "Speed" },
};
static_assert(std::size(kOutputs) == static_cast<size_t>(Out::kCount));

/// THE READINGS, once a block, for the picture: the wind, gusts so far (mod 65536), the beat's length, whether the host
/// gives a tempo; then per rotor (kRotorReadings each): its turns (0..1), its window now, its speed (in its Top's), its
/// governor's target (-1 none), its rung (-1 none), its Top (Hz) and its turn rate (Hz).
inline constexpr size_t kRotorReadings = 7;
/// THE SCOPE: each rotor's petal window over the last bar (kScopeBeats beats), kScopePoints points oldest first, each
/// the largest the window reached over its share of the bar (`scopeDecimationOf` samples), so a narrow petal still shows.
inline constexpr size_t kScopePoints = 48;
inline constexpr double kScopeBeats = 4.0;
[[nodiscard]] inline int scopeDecimationOf(double secondsPerBeat, double sampleRate) noexcept {
	return std::max(1, static_cast<int>(std::lround(kScopeBeats * secondsPerBeat * sampleRate / static_cast<double>(kScopePoints))));
}
enum class Reading : size_t {
	Wind,
	GustSeq,
	SecondsPerBeat,
	HaveTempo,
	PitchHz,         ///< the crown's ear: the pitch last heard clearly (0 none yet)
	PitchConfidence, ///< 0..1, smoothed: how clear it is now
	CrownAngle,      ///< the crown's turn, 0..1
	CrownWindow,     ///< the crown's window now
	Rotors,
	Scope = Rotors + kRotors * kRotorReadings, ///< then each rotor's kScopePoints points (`scopeReading`)
	kCount = Scope + kRotors * kScopePoints,
};
static_assert(static_cast<size_t>(Reading::kCount) <= 224, "the readings store holds 224 values per device");
[[nodiscard]] constexpr size_t scopeReading(int rotor, size_t point) noexcept {
	return static_cast<size_t>(Reading::Scope) + static_cast<size_t>(rotor) * kScopePoints + point;
}
enum class RotorReading : size_t { Angle, Shape, Speed, Target, Rung, TopHz, TurnHz };
[[nodiscard]] constexpr size_t rotorReading(int rotor, RotorReading r) noexcept {
	return static_cast<size_t>(Reading::Rotors) + static_cast<size_t>(rotor) * kRotorReadings + static_cast<size_t>(r);
}

extern const device::AudioOps kAudioOps;
extern const device::ModOps kModOps;
extern const device::TextOps kTextOps;
extern const device::NoteOps kNoteOps;
/// THE POST-FX LANE THIS DEVICE HOLDS (`pinwheel_lanes.h`), defined in `pinwheel_ops.cpp` — above the rack, in
/// `feathers-fx-sklitter` with the other holders.
extern const device::ContainerOps kContainerOps;

inline constexpr device::Descriptor kDescriptor {
	.traits = kTraits,
	.params = kParamDescs,
	.outputs = kOutputs,
	.audio = &kAudioOps,
	.mod = &kModOps,
	.notes = &kNoteOps,
	.container = &kContainerOps,
	.text = &kTextOps,
	.category = device::Category::ModulationFx,
};

} // namespace feathers::fx::pinwheel
