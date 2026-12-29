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

#include <cstdint>
#include <vector>

namespace feathers::fx::conv {

/// **THE FIRST IMPULSE RESPONSE: GENERATED, NOT LOADED** (generate the test ir).
/// Nothing in Feathers reads an audio file yet (backlog JD, scope `2026-09-24-featherverb-convolution-scope.md`),
/// so the convolution's first pass runs on a room made from a seed:
/// - silence for `kPredelaySeconds`;
/// - early reflections: `kEarlyTaps` taps between 6 and 60 ms, with different gains, signs and times on the
///   two channels, so the field is stereo from the first reflection;
/// - a diffuse tail: decorrelated noise in two bands split near 3 kHz, the lows decaying to -60 dB in
///   `kRt60Low` and the highs in `kRt60High`, so it darkens as it dies as a room does. It fades in over
///   `kTailFadeSeconds`, so it does not start with a step.
///
/// **UNIT ENERGY PER CHANNEL**, so noise convolved with it comes back at the input's level. Made at the
/// rate it will run at, so it is the same room in seconds at any rate. DETERMINISTIC in `seed`: the same
/// seed is the same bits. This allocates, so it belongs on the message thread, never the audio thread.
struct GeneratedIr {
	double sampleRate = 0.0;
	std::vector<float> left;
	std::vector<float> right;
};

inline constexpr double kPredelaySeconds = 0.007;
inline constexpr int kEarlyTaps = 14;
inline constexpr double kRt60Low = 2.2;
inline constexpr double kRt60High = 0.9;
inline constexpr double kBandSplitHz = 3000.0;
inline constexpr double kTailFadeSeconds = 0.004;
inline constexpr double kTailStartSeconds = 0.012;

[[nodiscard]] GeneratedIr generateTestIr(double sampleRate, double seconds = 2.5, uint32_t seed = 0x0f1e2d3cu);

/// **THE GENERATED ROOMS** (add generated plate and hall): rooms made from a seed,
/// browsable beside a folder's files so the browser has somewhere to go before any file is loaded. ROOM is the
/// first IR above (`kRoomSpec`, its bits unchanged); PLATE is dense from the first millisecond, no discrete
/// reflections, bright and even; HALL waits 20 ms, scatters 24 reflections over the next 100 and builds slowly into
/// a long dark tail.
struct RoomSpec {
	double predelay;   // seconds of silence first
	int earlyTaps;     // discrete reflections
	double earlyFrom;  // where they start, seconds
	double earlySpan;  // over how long
	double earlyDecay; // their fall, as an RT60
	double earlyGain;  // their level against the tail
	double rt60Low;    // the tail below `splitHz`
	double rt60High;   // and above it
	double splitHz;
	double tailStart;  // where the tail begins
	double tailFade;   // its build
	double seconds;    // the IR's length
	int shape = 0;     // a `RoomShape`
};

/// How a room's sound is laid out: a room that decays, one held flat and cut off, one that swells to its end, or a spring's repeating chirps.
enum RoomShape : int { kShapeNatural, kShapeGated, kShapeReverse, kShapeSpring };
inline constexpr RoomSpec kRoomSpec { kPredelaySeconds, kEarlyTaps, 0.006, 0.054, 0.25, 4.0, kRt60Low, kRt60High,
	                                  kBandSplitHz, kTailStartSeconds, kTailFadeSeconds, 2.5 };
inline constexpr RoomSpec kPlateSpec { 0.001, 0, 0.0, 0.0, 1.0, 0.0, 2.6, 1.8, 3000.0, 0.001, 0.002, 3.0 };
inline constexpr RoomSpec kHallSpec { 0.020, 24, 0.020, 0.100, 0.6, 3.0, 3.8, 1.9, 2500.0, 0.030, 0.080, 5.0 };
/// AMBIENCE (also generated ambiance): the air around a sound rather than a space — dense early reflections
/// over the first 25 ms and a tail gone in well under a second.
inline constexpr RoomSpec kAmbienceSpec { 0.002, 18, 0.003, 0.022, 0.12, 2.5, 0.6, 0.35, 3000.0, 0.004, 0.010, 1.0 };
/// CHAMBER is a small, bright, dense stone room; CATHEDRAL the longest, slow to build and dark; BOOTH a close, nearly dry box.
inline constexpr RoomSpec kChamberSpec { 0.012, 20, 0.008, 0.060, 0.5, 3.0, 1.6, 1.1, 3500.0, 0.018, 0.012, 2.0 };
inline constexpr RoomSpec kCathedralSpec { 0.035, 30, 0.035, 0.160, 1.2, 2.5, 5.2, 2.4, 1800.0, 0.060, 0.250, 6.0 };
inline constexpr RoomSpec kBoothSpec { 0.001, 10, 0.002, 0.012, 0.06, 4.0, 0.25, 0.18, 3000.0, 0.003, 0.004, 0.5 };
/// SPRING repeats a falling chirp; GATED holds a dense wash level and cuts it; REVERSE swells up to its last sample.
inline constexpr RoomSpec kSpringSpec { 0.004, 0, 0.0, 0.0, 1.0, 0.0, 2.0, 2.0, 3000.0, 0.004, 0.002, 2.5, kShapeSpring };
inline constexpr RoomSpec kGatedSpec { 0.002, 0, 0.0, 0.0, 1.0, 0.0, 6.0, 4.0, 3000.0, 0.004, 0.004, 0.4, kShapeGated };
inline constexpr RoomSpec kReverseSpec { 0.002, 0, 0.0, 0.0, 1.0, 0.0, 1.4, 1.1, 3000.0, 0.004, 0.004, 1.2, kShapeReverse };
/// How long a gated room holds before it closes, and the length of the closing.
inline constexpr double kGateHoldSeconds = 0.3;
inline constexpr double kGateCloseSeconds = 0.02;
inline constexpr int kGeneratedRoom = 0;
inline constexpr int kGeneratedPlate = 1;
inline constexpr int kGeneratedHall = 2;
inline constexpr int kGeneratedAmbience = 3;
inline constexpr int kGeneratedChamber = 4;
inline constexpr int kGeneratedCathedral = 5;
inline constexpr int kGeneratedBooth = 6;
inline constexpr int kGeneratedSpring = 7;
inline constexpr int kGeneratedGated = 8;
inline constexpr int kGeneratedReverse = 9;
inline constexpr int kGeneratedRooms = 10;
[[nodiscard]] const RoomSpec& roomSpec(int which) noexcept;
[[nodiscard]] const char* generatedRoomName(int which) noexcept;
/// One of them, at its own length. Allocates: message thread.
[[nodiscard]] GeneratedIr generateRoom(int which, double sampleRate, uint32_t seed = 0x0f1e2d3cu);

} // namespace feathers::fx::conv
