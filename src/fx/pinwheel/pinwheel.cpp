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


// THE PINWHEEL's RENDER: the rotors run AHEAD of the sound, in a ring — the mod road's tick computes the next tick's
// samples of them (or the sound does, on a host that does not tick them), and the sound reads them back one by one. So
// the curves the tick publishes are the curves that shaped the sound. Every sample the wind follower and the predator
// listen, a gust is queued for the rotors' next sample, the five effects act in turn — Repeat, Crush, Filter, Gate, Pan —
// each by the largest window of the rotors routed to it, the air breathes on each leading edge, and the line bends it.
// See `pinwheel_types.h`.

#include "fx/pinwheel/pinwheel.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <new>
#include <numbers>

namespace feathers::fx::pinwheel {

namespace {

constexpr double kTwoPi = 2.0 * std::numbers::pi;
constexpr double kQuietSeconds = 0.25;
constexpr double kBypassSeconds = 0.005; ///< Enabled's crossfade to the sound itself and back: no click either way
// THE PREDATOR (Marble Run's): max(|L|, |R|) above 30 Hz, a fast follower against a slow one.
constexpr double kOnsetHighPassHz = 30.0;
constexpr double kOnsetFastSeconds = 0.001;
constexpr double kOnsetFastFallSeconds = 0.020;
constexpr double kOnsetSlowSeconds = 0.100;
constexpr double kOnsetSlowFallSeconds = 0.025;
constexpr float kOnsetRatio = 2.0f;
constexpr float kRearmRatio = 1.25f;
constexpr float kOnsetFloor = 3.16e-3f;
constexpr double kMinHitSeconds = 0.030;

double stepFor(double seconds, double rate) {
	return 1.0 - std::exp(-1.0 / std::max(1.0, seconds * rate));
}

float floored(float x) {
	return x < 1.0e-12f ? 0.0f : x;
}

double snapped(double x) {
	return std::fabs(x) < static_cast<double>(kSnap) ? 0.0 : x;
}

double wrapHalf(double x) {
	return x - std::floor(x + 0.5);
}

double frac(double x) {
	return x - std::floor(x);
}

/// ONE STEP OF A TPT STATE-VARIABLE FILTER; returns { low, band }.
struct LowBand {
	double low = 0.0;
	double band = 0.0;
};
LowBand svfStep(Svf& f, double x, double g, double k) {
	const double a1 = 1.0 / (1.0 + g * (g + k));
	const double a2 = g * a1;
	const double a3 = g * a2;
	const double v3 = x - f.ic2;
	const double v1 = a1 * f.ic1 + a2 * v3;
	const double v2 = f.ic2 + a2 * f.ic1 + a3 * v3;
	f.ic1 = snapped(2.0 * v1 - f.ic1);
	f.ic2 = snapped(2.0 * v2 - f.ic2);
	return { v2, v1 };
}

} // namespace

//--------------------------------------------------------------------------------------------------//
// THE EFFECTS.                                                                                       //
//--------------------------------------------------------------------------------------------------//

void FilterDoes::processEars(double& l, double& r, double octaves, double octavesR, FilterType type, double cutoffHz,
                             float reso, double sampleRate, float drive, bool steep) noexcept {
	// OFF: the sound itself, bit for bit, and no work.
	if (type == FilterType::Off) {
		lastHz = 0.0;
		return;
	}
	// ON: a static filter at Cutoff, each ear moved by its own `octaves` (a routed petal's Depth x shape, its ear's).
	const double k = shadeDampingOf(reso);
	const auto ear = [&](double x, Svf& a, Svf& b, double oct) {
		const double hz = filterHzOf(cutoffHz, oct, sampleRate);
		const double g = std::tan(std::numbers::pi * hz / sampleRate);
		const double xin = drive > 0.0f ? driveOf(x, drive) : x;
		const auto stage = [&](Svf& f, double in, double kk) {
			const LowBand o = svfStep(f, in, g, kk);
			switch (type) {
			case FilterType::HP: return in - kk * o.band - o.low;
			case FilterType::BP: return kk * o.band;
			default: return o.low;
			}
		};
		// SLOPE 24: two stages of the same type in series, the first at Butterworth's damping, Reso on the second.
		return std::pair<double, double> { steep ? stage(b, stage(a, xin, std::numbers::sqrt2), k) : stage(a, xin, k), hz };
	};
	const auto [yl, hzL] = ear(l, svf[0], svf2[0], octaves);
	const auto [yr, hzR] = ear(r, svf[1], svf2[1], octavesR);
	(void)hzR;
	lastHz = hzL;
	l = yl;
	r = yr;
}

void PanDoes::process(double& l, double& r, double shape, double depth, float spread, float width, int mode, double across,
                      float haas, double sampleRate) noexcept {
	const bool sweep = mode == static_cast<int>(PanMode::Sweep);
	const bool orbit = mode == static_cast<int>(PanMode::Orbit);
	// ORBIT's SIDE, for the engine's far-ear stage (the delay and the shadow live on its line); here no throw.
	orbitSide = orbit ? orbitSideOf(across, shape, depth, spread) : 0.0;
	// EACH PASS THROWS THE OTHER WAY: the side flips on every leading edge.
	if (shape > 0.0 && !covering) {
		dir = -dir;
	}
	covering = shape > 0.0;
	// WIDTH: the side narrows as the petal covers, before the throw.
	if (width > 0.0f) {
		const double nar = std::clamp(static_cast<double>(width), 0.0, 1.0) * std::clamp(depth, 0.0, 1.0) * shape;
		const double mid = 0.5 * (l + r);
		const double side = 0.5 * (l - r) * (1.0 - nar);
		l = mid + side;
		r = mid - side;
	}
	// FLIP: this pass thrown one way; SWEEP: carried across the petal, the leading side to the trailing; ORBIT: no throw
	// (the head does the placing: the far ear later, quieter and duller, in the engine's line stage).
	const double p = orbit ? 0.0
	                 : sweep ? sweepThrowOf(across, shape, depth, spread)
	                         : dir * std::clamp(depth, 0.0, 1.0) * shape * std::clamp(static_cast<double>(spread), 0.0, 1.0);
	lastThrow = p;
	if (p != 0.0) {
		const PanGains g = panGainsOf(p);
		const double m = 0.5 * (l + r);
		const double fl = l + g.fold * (m - l);
		const double fr = r + g.fold * (m - r);
		l = g.left * fl;
		r = g.right * fr;
	}
	// HAAS: each ear's recent past kept always (so it engages without a seam); the far ear crossfaded toward its own, the
	// delay gliding to the knob's. At 0, and once the glide has reached 0, the sound untouched.
	constexpr int mask = kHaasLine - 1;
	write = (write + 1) & mask;
	lineL[static_cast<size_t>(write)] = static_cast<float>(l);
	lineR[static_cast<size_t>(write)] = static_cast<float>(r);
	const double target = haas > 0.0f ? std::min(static_cast<double>(kHaasLine - 2),
	                                              std::clamp(static_cast<double>(haas), 0.0, 1.0) * kHaasSeconds * sampleRate)
	                                  : 0.0;
	if (target == 0.0 && delay == 0.0) {
		return;
	}
	delay += (1.0 - std::exp(-1.0 / (kHaasGlideSeconds * sampleRate))) * (target - delay);
	if (target == 0.0 && delay < 1.0e-3) {
		delay = 0.0;
	}
	const bool moving = sweep || orbit; // HAAS's far ear follows the position across, as a Sweep's does
	const double a = std::clamp(depth, 0.0, 1.0) * shape * (moving ? std::fabs(2.0 * std::clamp(across, 0.0, 1.0) - 1.0) : 1.0);
	if (a <= 0.0 || delay <= 0.0) {
		return;
	}
	const auto past = [&](const std::array<float, kHaasLine>& line) {
		const int whole = static_cast<int>(std::floor(delay));
		const double fr = delay - whole;
		const double x0 = line[static_cast<size_t>((write - whole) & mask)];
		const double x1 = line[static_cast<size_t>((write - whole - 1) & mask)];
		return x0 + fr * (x1 - x0);
	};
	// THE FAR EAR, away from the throw: thrown right (or swept past the middle), the left.
	const bool farLeft = moving ? across > 0.5 : dir > 0.0;
	if (farLeft) {
		l += a * (past(lineL) - l);
	}
	else {
		r += a * (past(lineR) - r);
	}
}

void CrushDoes::processEars(double& l, double& r, double shape, double shapeR, double depth, float balance, float jitter,
                            float tone, double sampleRate, float fold, float mix) noexcept {
	const double toneStep = tone < 1.0f ? 1.0 - std::exp(-kTwoPi * crushToneHzOf(tone) / sampleRate) : 0.0;
	// ONE EAR: its amount from its own petal, its own hold count and Jitter stream, its own held value and Tone.
	const auto ear = [&](double& x, double a, int& count, uint64_t& stream, double& held, double& toneS, bool isLeft) {
		if (a <= 0.0) {
			count = 0;
			toneS = x; // Tone's lowpass follows the sound between petals, so the next petal starts where it is
			return;
		}
		const double clean = x;
		// FOLD: driven by 1 + kFoldGain x fold x a and folded back into +-1, before the bits.
		if (fold > 0.0f) {
			x = foldOf((1.0 + kFoldGain * std::clamp(static_cast<double>(fold), 0.0, 1.0) * a) * x);
		}
		if (--count <= 0) {
			// THE BALANCE: how much of the amount is bits, how much rate; JITTER wobbles each hold about the rate's.
			count = crushHoldOf(a * crushRateShareOf(balance));
			if (jitter > 0.0f) {
				stream = stream * 6364136223846793005ull + 1442695040888963407ull;
				const double u = static_cast<double>(stream >> 11) * (1.0 / 9007199254740992.0);
				count = std::max(1, static_cast<int>(std::lround(count * (1.0 + 0.5 * std::clamp(static_cast<double>(jitter), 0.0, 1.0) * (2.0 * u - 1.0)))));
			}
			if (isLeft) {
				lastHold = count;
			}
			// NO BIT REDUCTION ASKED (the balance all rate): the held value is the sound as it came, not on any grid.
			const double bits = a * crushBitsShareOf(balance);
			const double step = crushStepOf(bits);
			held = bits > 0.0 ? step * std::round(x / step) : x;
		}
		x += std::min(1.0, kCrushBlend * a) * (held - x);
		// TONE: a lowpass on the crushed sound, bypassed at the top.
		if (tone < 1.0f) {
			toneS += toneStep * (x - toneS);
			toneS = std::fabs(toneS) < 1.0e-30 ? 0.0 : toneS;
			x = toneS;
		}
		else {
			toneS = x;
		}
		// MIX: the crushed sound against the clean; at 1 all crushed.
		if (mix < 1.0f) {
			x = clean + std::clamp(static_cast<double>(mix), 0.0, 1.0) * (x - clean);
		}
	};
	ear(l, std::clamp(depth, 0.0, 1.0) * shape, left, rng, heldL, toneL, true);
	ear(r, std::clamp(depth, 0.0, 1.0) * shapeR, leftR, rngR, heldR, toneR, false);
}

void GateDoes::processEars(double& l, double& r, double shape, double shapeR, double depth, bool invert, float smoothing,
                           float duck, double wind, double sampleRate, float hold, float curve) noexcept {
	const double smoothStep = smoothing > 0.0f
	                              ? 1.0 - std::exp(-1.0 / (std::clamp(static_cast<double>(smoothing), 0.0, 1.0) * kGateSmoothSeconds * sampleRate))
	                              : 0.0;
	const int holdFor = hold > 0.0f ? static_cast<int>(std::lround(std::clamp(static_cast<double>(hold), 0.0, 1.0) * kGateHoldSeconds * sampleRate)) : 0;
	// DUCK: the dip as deep as the sound is loud.
	const double k = std::clamp(static_cast<double>(duck), 0.0, 1.0);
	const double d = k > 0.0 ? depth * (1.0 - k + k * std::clamp(wind, 0.0, 1.0)) : depth;
	// ONE EAR's GAIN from its own petal.
	const auto gainOf = [&](Ear& e, double s) {
		// SMOOTH: the drive follows the window through a one-pole; at 0 it is the window itself.
		if (smoothing > 0.0f) {
			e.smooth += smoothStep * (s - e.smooth);
			e.smooth = std::fabs(e.smooth) < 1.0e-30 ? 0.0 : e.smooth;
		}
		else {
			e.smooth = s;
		}
		// SHAPE, then HOLD: the dip's curve, then its deepest held for Hold before it lifts, let go no faster than a floor.
		double drive = gateShapedOf(invert ? 1.0 - e.smooth : e.smooth, curve);
		if (hold > 0.0f) {
			if (drive >= e.held) {
				e.held = drive;
				e.holdLeft = holdFor;
			}
			else if (e.holdLeft > 0) {
				--e.holdLeft;
			}
			else {
				e.held = std::max(drive, e.held - 1.0 / (kMinEdgeSeconds * sampleRate));
			}
			drive = e.held;
		}
		else {
			e.held = drive;
			e.holdLeft = 0;
		}
		return 1.0 - d * drive;
	};
	lastGain = gainOf(ears[0], shape);
	lastGainR = gainOf(ears[1], shapeR);
	l *= lastGain;
	r *= lastGainR;
}

void RepeatDoes::reset() noexcept {
	lineL.fill(0.0f);
	lineR.fill(0.0f);
	write = 0;
	quiet = kRepeatLine;
	ears = {};
	lastRoll = 0.0;
	lastLoop = 0;
}

double RepeatDoes::rollOf(Ear& e, const std::array<float, kRepeatLine>& line, double shape, int sliceSamples,
                          double sampleRate, float decay, float pitch, bool reverse, float stutter, bool left) noexcept {
	constexpr int mask = kRepeatLine - 1;
	// A LEADING EDGE, or a slice held past half the line, starts a slice where the sound is now.
	if (shape > 0.0 && (!e.covering || e.t >= kRepeatHold)) {
		e.start = write;
		e.t = 0;
		e.slice = std::max(2, sliceSamples);
		e.loopNo = 0;
		e.loopAt = 0;
		e.loopLen = e.slice;
		e.curSlice = e.slice;
		e.prevSlice = e.slice;
	}
	e.covering = shape > 0.0;
	if (!e.covering) {
		return 0.0;
	}
	const auto at = [&](int k) { return static_cast<double>(line[static_cast<size_t>((e.start + k) & mask)]); };
	const int seam = std::max(1, static_cast<int>(std::lround(kRepeatSeamSeconds * sampleRate)));
	const double rate = repeatRateOf(pitch);
	const bool plain = rate == 1.0 && !reverse;
	// THE LOOP NOW PLAYING: loop 0 the live pass (the slice), loop k >= 1 a repeat reading the slice's first S_k samples
	// (Stutter's; the slice at 0) at `rate`, lasting S_k / rate. At Stutter 0 and a steady rate this is t / slice and
	// t % slice (plain), or 1 + (t - slice) / len and (t - slice) % len (pitched or reversed), exactly.
	while (e.t - e.loopAt >= e.loopLen) {
		e.loopAt += e.loopLen;
		++e.loopNo;
		e.prevSlice = e.curSlice;
		e.curSlice = stutterSliceOf(e.slice, e.loopNo, stutter, seam);
		e.loopLen = plain ? e.curSlice : std::max(1, static_cast<int>(std::lround(static_cast<double>(e.curSlice) / rate)));
	}
	const int i = e.t - e.loopAt;
	const int loop = e.loopNo;
	double rep = 0.0;
	if (loop == 0 || plain) {
		// THE LIVE PASS, AND PLAIN REPEATS: the slice read straight, each loop's seam faded from where the one before would
		// have gone on.
		rep = at(i);
		if (loop > 0 && i < seam) {
			const double u = static_cast<double>(i + 1) / static_cast<double>(seam);
			rep = at(e.prevSlice + i) + u * (rep - at(e.prevSlice + i));
		}
	}
	else {
		// PITCHED OR REVERSED REPEATS: each loop reads its slice at `rate` samples a sample (backwards with Reverse), faded
		// in and out over the seam.
		const int len = e.loopLen;
		double pos = std::min(static_cast<double>(i) * rate, static_cast<double>(e.curSlice - 1));
		if (reverse) {
			pos = static_cast<double>(e.curSlice - 1) - pos;
		}
		const int p0 = static_cast<int>(std::floor(pos));
		const double fr = pos - p0;
		rep = at(p0) + fr * (at(p0 + 1) - at(p0));
		rep *= std::min({ 1.0, static_cast<double>(i + 1) / seam, static_cast<double>(len - i) / seam });
	}
	// DECAY: the k-th repeat (1 - Decay)^k as loud.
	if (decay > 0.0f && loop > 0) {
		rep *= std::pow(1.0 - std::clamp(static_cast<double>(decay), 0.0, 1.0), loop);
	}
	++e.t;
	if (left) {
		lastRoll = rep;
		lastLoop = loop;
	}
	return rep;
}

void RepeatDoes::processEars(double& l, double& r, double shape, double shapeR, int sliceSamples, double depth,
                             double sampleRate, float decay, float pitch, bool reverse, float stutter) noexcept {
	constexpr int mask = kRepeatLine - 1;
	write = (write + 1) & mask;
	lineL[static_cast<size_t>(write)] = static_cast<float>(l);
	lineR[static_cast<size_t>(write)] = static_cast<float>(r);
	quiet = (l == 0.0 && r == 0.0) ? std::min(quiet + 1, kRepeatLine) : 0;
	// EACH EAR's ROLL BY ITS OWN PETAL, blended into it by Depth x its own shape.
	if (shape > 0.0 || ears[0].covering) {
		const double rep = rollOf(ears[0], lineL, shape, sliceSamples, sampleRate, decay, pitch, reverse, stutter, true);
		if (ears[0].covering) {
			l += std::clamp(depth, 0.0, 1.0) * shape * (rep - l);
		}
	}
	if (shapeR > 0.0 || ears[1].covering) {
		const double rep = rollOf(ears[1], lineR, shapeR, sliceSamples, sampleRate, decay, pitch, reverse, stutter, false);
		if (ears[1].covering) {
			r += std::clamp(depth, 0.0, 1.0) * shapeR * (rep - r);
		}
	}
}

//--------------------------------------------------------------------------------------------------//
// THE PINWHEEL.                                                                                     //
//--------------------------------------------------------------------------------------------------//

void Pinwheel::prepare(double sampleRate) noexcept {
	sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
	envUp_ = stepFor(kWindAttackSeconds, sampleRate_);
	envDown_ = stepFor(kWindReleaseSeconds, sampleRate_);
	onsetHighPassStep_ = 1.0 - std::exp(-kTwoPi * kOnsetHighPassHz / sampleRate_);
	fastUp_ = stepFor(kOnsetFastSeconds, sampleRate_);
	fastDown_ = stepFor(kOnsetFastFallSeconds, sampleRate_);
	slowStep_ = stepFor(kOnsetSlowSeconds, sampleRate_);
	slowFall_ = stepFor(kOnsetSlowFallSeconds, sampleRate_);
	fadeLength_ = std::max(1, static_cast<int>(std::lround(kRetrigFadeSeconds * sampleRate_)));
	crownFadeStep_ = 1.0 - std::exp(-1.0 / (kCrownFadeSeconds * sampleRate_));
	ear_.prepare(sampleRate_);
	minHitSamples_ = static_cast<uint64_t>(std::max(1L, std::lround(kMinHitSeconds * sampleRate_)));
	quietLimit_ = static_cast<uint64_t>(std::lround(kQuietSeconds * sampleRate_));
	poisson_.setSampleRate(sampleRate_);
	mix_.prepare(sampleRate_);
	bypassStep_ = 1.0 / std::max(1.0, kBypassSeconds * sampleRate_);
	shadowStep_ = 1.0 - std::exp(-kTwoPi * kOrbitShadowHz / sampleRate_);
	itdMax_ = kOrbitItdSeconds * sampleRate_;
	reset();
}

void Pinwheel::reset() noexcept {
	rotors_ = {};
	ear_.reset();
	crownTheta_ = 0.0;
	crownHz_ = 0.0;
	crownFade_ = 1.0;
	glideLog2_ = 0.0;
	glideHeld_ = false;
	lastCrown_ = 0.0;
	pendingRetrig_ = false;
	fadeLeft_ = 0;
	fadeTheta_ = {};
	fadeHz_ = {};
	fadeRestart_ = false;
	traced_ = kRetrigTrace;
	retrigs_ = 0;
	retrigAngles_ = {};
	beatsHead_ = 0.0;
	beats_ = 0.0;
	drive_ = 0.0;
	turb_ = 0.0;
	turbTo_ = 0.0;
	turbLeft_ = 0;
	pendingGust_ = 0.0;
	read_ = 0;
	pending_ = 0;
	windowed_ = false;
	env_ = 0.0;
	onsetLowL_ = onsetLowR_ = 0.0;
	onsetFast_ = onsetSlow_ = 0.0f;
	armed_ = true;
	sinceHit_ = 0;
	trigEdge_ = {};
	lastStep_ = INT64_MIN;
	clockRate_ = -1;
	repeat_.reset();
	crush_.reset();
	filter_.reset();
	gate_.reset();
	pan_.reset();
	prevShape_ = {};
	breath_ = {};
	breathDecay_ = {};
	airSvf_ = {};
	for (auto& sc : scope_) {
		sc.fill(0.0f);
	}
	scopePeak_ = {};
	scopeHead_ = 0;
	scopeLeft_ = 0;
	lineL_.fill(0.0f);
	lineR_.fill(0.0f);
	lineAt_ = 0;
	lineQuiet_ = kLineSamples;
	hp_.reset();
	mix_.reset();
	notes_.reset();
	key_ = -1;
	quiet_ = quietLimit_;
	bypass_ = target_.enabled ? 0.0 : 1.0; // a device loaded Off starts as the sound itself, no fade from the chop
	shadow_ = {};
	lastOrbitItd_ = 0.0;
	lastKick_ = 0.0;
	kickedSpeed_ = 0.0;
	seedLatched_ = -1;
	lastTurn_ = 0.0;
	lastShape_ = {};
	lastAcross_ = {};
	lastShapeR_ = {};
	lastDriveR_ = {};
	windowR_ = {};
	lastAngle_ = {};
	lastPassHz_ = {};
	lastDrive_ = {};
}

void Pinwheel::setTransportClock(const device::TransportClock& clock) noexcept {
	clock_ = clock;
	// A STOPPED TRANSPORT's POSITION STANDS STILL, and a rotor that took it would be held to one place on the grid:
	// the song's beat is taken only while it plays, and the pinwheel counts its own otherwise.
	if (!clock.playing || !clock.havePositionBeats()) {
		return;
	}
	// THE SONG's BEAT AT THE RING's HEAD: the block starts at the read end, and the ring runs `pending_` samples past it.
	const double bps = 1.0 / (secondsPerBeat() * sampleRate_);
	const double head = clock.songPositionBeats + static_cast<double>(pending_) * bps;
	if (std::fabs(head - beatsHead_) > 0.05) {
		beatsHead_ = head;
	}
	beats_ = clock.songPositionBeats;
}

void Pinwheel::latchSeed() noexcept {
	// THE SEED IS THE PATCH's: every stream starts from it, at a reset and whenever it changes.
	if (seedLatched_ == target_.seed) {
		return;
	}
	seedLatched_ = target_.seed;
	const uint64_t seed = static_cast<uint64_t>(static_cast<uint32_t>(target_.seed));
	rng_ = (seed + 1) * 0x9e3779b97f4a7c15ull;
	noiseRng_ = (seed + 7) * 0xbf58476d1ce4e5b9ull;
	poisson_.seed(seed ^ 0x70696e776865656cull);
	crush_.seed((seed + 13) * 0x94d049bb133111ebull);
	turbLeft_ = 0;
}

double Pinwheel::nextUnit() noexcept {
	rng_ ^= rng_ << 13;
	rng_ ^= rng_ >> 7;
	rng_ ^= rng_ << 17;
	return static_cast<double>(rng_ >> 11) * (1.0 / 9007199254740992.0);
}

double Pinwheel::nextNoise() noexcept {
	noiseRng_ ^= noiseRng_ << 13;
	noiseRng_ ^= noiseRng_ >> 7;
	noiseRng_ ^= noiseRng_ << 17;
	return static_cast<double>(noiseRng_ >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

void Pinwheel::kick() noexcept {
	// A GUST: an impulse of torque, Gust x kGustKick (each rotor moved by it over its own Mass), seeded 1 +- kGustSpread.
	const double gust = std::clamp(static_cast<double>(target_.gust), 0.0, 1.0);
	++gusts_;
	if (gust <= 0.0) {
		return;
	}
	const double spread = 1.0 + kGustSpread * (2.0 * nextUnit() - 1.0);
	pendingGust_ += gust * kGustKick * spread;
}

double Pinwheel::heardHz() const noexcept {
	if (crownGlideOff(static_cast<double>(target_.crownGlide))) {
		return ear_.hz();
	}
	return glideHeld_ ? std::exp2(glideLog2_) : 0.0;
}

void Pinwheel::stepGlide() noexcept {
	// ONE SAMPLE OF THE GLIDE: toward the ear's pitch in log2 Hz; held while nothing is heard; the first pitch lands at
	// once (there is nothing to slide from). Off, it costs nothing and the ear is read directly (`heardHz`); turned on, it
	// starts at the pitch heard then.
	const double glide = static_cast<double>(target_.crownGlide);
	if (crownGlideOff(glide)) {
		glideHeld_ = false;
		return;
	}
	const double hz = ear_.hz();
	if (!(hz > 0.0)) {
		return;
	}
	const double to = std::log2(hz);
	if (!glideHeld_) {
		glideLog2_ = to;
		glideHeld_ = true;
		return;
	}
	if (!(target_.crownGlide == glideFor_)) {
		glideFor_ = target_.crownGlide;
		glideStep_ = crownGlideStepOf(glide, sampleRate_);
	}
	glideLog2_ += (to - glideLog2_) * glideStep_;
}

Pinwheel::RotorLaw Pinwheel::lawOf(int k) const noexcept {
	const RotorSettings& r = target_.rotors[static_cast<size_t>(k)];
	double top = topHzOf(r.topRate, secondsPerBeat(), r.track == static_cast<int>(Track::Note), key_);
	// TRACKING THE SOUND's PITCH: Top x the pitch last heard clearly over middle C (held while none is clear), at the
	// Crown's Ratio (as the crown turns at the heard pitch x Ratio), whether or not the Crown is on.
	const double heard = heardHz();
	if (r.track == static_cast<int>(Track::Pitch) && heard > 0.0) {
		top = std::min(top * heard * crownRatioOf(target_.crownNum, target_.crownDen) / kTrackRefHz, 4000.0);
	}
	return { massOf(r.mass), dragOf(r.drag), top };
}

bool Pinwheel::earNeeded() const noexcept {
	// THE EAR LISTENS ONLY WHILE SOMETHING HEARS IT: the crown, or a rotor tracking the sound's pitch.
	if (target_.crownOn) {
		return true;
	}
	for (const RotorSettings& r : target_.rotors) {
		if (r.track == static_cast<int>(Track::Pitch)) {
			return true;
		}
	}
	return false;
}

void Pinwheel::stepRotor(RotorState& r, const RotorSettings& rs, const RotorLaw& law, double drive, double kick,
                         const Coupling& couple) noexcept {
	// ONE SAMPLE OF ONE ROTOR: its own law (the free law, its governor's pull and phase, Drive), the brake, and for a
	// clutched rotor the clutch's pull toward Ratio x rotor 1.
	const double dt = 1.0 / sampleRate_;
	const double g = std::clamp(static_cast<double>(rs.governor), 0.0, 1.0);
	// TOP MOVED (Track following a note or a pitch, a tempo change): THE TURNING CARRIES ACROSS. The speed is held as a share
	// of Top, so it is rescaled to keep its turns a second, and the rotor then approaches its new equilibrium over its own
	// Mass and Drag. Before, the share stood still and the turns a second stepped with Top: a note under middle C, Track on
	// Note, braked a coasting rotor in one sample.
	if (r.topHz > 0.0 && law.topHz > 0.0 && law.topHz != r.topHz) {
		r.s *= r.topHz / law.topHz;
	}
	r.topHz = law.topHz;
	// DRIVE: motored as a full wind would blow it, whatever the wind does (Brake, below, still wins).
	if (rs.drive) {
		drive = std::max(drive, kDriveWind);
	}
	double accel = 0.0;
	if (target_.brake) {
		accel = -brakeDecelOf(law.mass, brakeSecondsOf(target_.brakeTime));
		r.target = -1.0;
	}
	else {
		accel = freeAccelOf(r.s, drive, law.c, law.mass);
		if (g > 0.0) {
			const double spb = secondsPerBeat();
			const int rate = std::clamp(target_.rate, 0, static_cast<int>(device::kDivisionCount) - 1);
			double div = device::kDivisionBeats[static_cast<size_t>(rate)];
			if (rs.steps) {
				r.rung = rungOf(freeSpeedOf(drive, law.c) * law.topHz, r.rung, law.topHz, spb);
				div = stepBeatsOf(r.rung);
			}
			const double turnHz = std::min(1.0 / (div * spb), kMaxTurnHz);
			const double tau = governorTauOf(law.mass);
			const double err = wrapHalf(frac(beatsHead_ / div) - frac(r.theta));
			const double want = (turnHz + g * g * err / (4.0 * tau)) / law.topHz;
			r.target = turnHz / law.topHz;
			accel = (1.0 - g) * accel + g * (want - r.s) / tau;
		}
		else {
			r.target = -1.0;
		}
	}
	double step = accel * dt + kick / law.mass;
	if (couple.clutch > 0.0) {
		// THE CLUTCH: its own law fades as it engages, and the pull toward Ratio x rotor 1 takes over, a phase pull with it
		// only as it nears 1.
		const double c = couple.clutch;
		const double err = wrapHalf(frac(couple.theta) - frac(r.theta));
		const double want = (couple.turnHz + clutchPhaseWeightOf(c) * err / kClutchPhaseSeconds) / law.topHz;
		step = (1.0 - c) * step + c * (want - r.s) / (kClutchTau * law.mass) * dt;
	}
	// THE CEILING NEVER CUTS A SPEED THE ROTOR ALREADY HAS (a Top that fell under a fast rotor): its drag brings it down.
	r.s = std::clamp(r.s + step, 0.0, std::max(kMaxSpeed, r.s));
	r.turnHz = std::min(r.s * law.topHz, kMaxTurnHz);
	r.theta += r.turnHz * dt;
	r.theta -= kThetaCycle * std::floor(r.theta / kThetaCycle);
}

void Pinwheel::advance(int n) noexcept {
	// THE ROTORS, n samples further ahead of the sound.
	latchSeed();
	const double wind = std::clamp(static_cast<double>(target_.wind), 0.0, 1.0) * windOf(env_);
	const double breeze = std::clamp(static_cast<double>(target_.breeze), 0.0, 1.0);
	const int turbPeriod = std::max(1, static_cast<int>(std::lround(sampleRate_ / kTurbulenceHz)));
	const double turbStep = stepFor(0.5 / kTurbulenceHz, sampleRate_);
	const double bps = 1.0 / (secondsPerBeat() * sampleRate_);
	const double phase = std::clamp(static_cast<double>(target_.phase), 0.0, 1.0);
	std::array<RotorLaw, kRotors> laws {};
	for (int k = 0; k < kRotors; ++k) {
		laws[static_cast<size_t>(k)] = lawOf(k);
		// EACH ROTOR's PETALS, Symmetry and all, once a call: the same per-petal values the picture draws.
		const RotorSettings& rs = target_.rotors[static_cast<size_t>(k)];
		const Symmetry sym = symmetryOf(rs.symZone, rs.sym[static_cast<size_t>(std::clamp(rs.symZone, 0, static_cast<int>(SymZone::kCount) - 1))]);
		const double width = petalWidthOf(rs.width);
		for (int j = 0; j < kPetalsMax; ++j) {
			petals_[static_cast<size_t>(k)][static_cast<size_t>(j)] = petalOf(j, rs.petals, width, rs.edge, sym);
		}
	}
	for (int i = 0; i < n && pending_ < kRing; ++i) {
		// TURBULENCE: a seeded walk, a new place every 1 / kTurbulenceHz, eased toward.
		if (--turbLeft_ <= 0) {
			turbLeft_ = turbPeriod;
			turbTo_ = 2.0 * nextUnit() - 1.0;
		}
		turb_ += (turbTo_ - turb_) * turbStep;
		const double drive = (wind + breeze) * (1.0 + kTurbulence * turb_);
		drive_ = drive;
		// A RETRIGGER waiting for this sample, and whether it stops the rotors dead (Restart).
		const bool retrig = pendingRetrig_;
		pendingRetrig_ = false;
		const bool restart = retrig && target_.retrigMode == static_cast<int>(RetrigMode::Restart);
		// A GUST ARRIVING WITH A RESTART waits a sample: it lands on the first sample from rest, not into the stop.
		const double gust = target_.brake || restart ? 0.0 : pendingGust_;
		if (!restart || target_.brake) {
			pendingGust_ = 0.0;
		}
		// THE OFFSET EACH ROTOR's ANGLE CARRIES: Phase for rotor 1 and a free rotor, Ratio x Phase for a clutched one.
		std::array<double, kRotors> offset {};
		for (int k = 0; k < kRotors; ++k) {
			const RotorSettings& rs = target_.rotors[static_cast<size_t>(k)];
			offset[static_cast<size_t>(k)] = (k > 0 && rs.clutch > 0.0f ? ratioOf(rs.ratio) : 1.0) * phase;
		}
		// A RETRIGGER: the old pattern's angles kept to fade out beneath the new (at the speed it had), then the turns
		// snapped to 0 — and under Restart every speed with them.
		if (retrig) {
			for (int k = 0; k < kRotors; ++k) {
				fadeTheta_[static_cast<size_t>(k)] = rotors_[static_cast<size_t>(k)].theta + offset[static_cast<size_t>(k)];
				fadeHz_[static_cast<size_t>(k)] = rotors_[static_cast<size_t>(k)].turnHz;
			}
			fadeLeft_ = fadeLength_;
			fadeRestart_ = restart;
			traced_ = 0;
			++retrigs_;
		}
		const auto rest = [](RotorState& r) {
			r.s = 0.0;
			r.turnHz = 0.0;
			r.theta = 0.0;
		};
		// ROTOR 1, the master, always free; rotors 2 and 3 free on their own, or geared to it.
		stepRotor(rotors_[0], target_.rotors[0], laws[0], drive, gust, Coupling {});
		if (gust > 0.0) {
			lastKick_ = gust;
			kickedSpeed_ = rotors_[0].s;
		}
		if (restart) {
			rest(rotors_[0]);
		}
		else if (retrig) {
			rotors_[0].theta = 0.0;
		}
		Ahead& a = ring_[static_cast<size_t>((read_ + pending_) & (kRing - 1))];
		const double fade = fadeLeft_ > 0 ? 1.0 - static_cast<double>(fadeLeft_) / static_cast<double>(fadeLength_) : 1.0;
		for (int k = 0; k < kRotors; ++k) {
			const RotorSettings& rs = target_.rotors[static_cast<size_t>(k)];
			const auto ks = static_cast<size_t>(k);
			RotorState& r = rotors_[ks];
			if (k > 0) {
				const double ratio = ratioOf(rs.ratio);
				const double clutch = std::clamp(static_cast<double>(rs.clutch), 0.0, 1.0);
				if (clutch >= 1.0) {
					// LOCKED: Ratio x rotor 1's turns, modulo 12 (every Ratio x 12 whole), so continuous and on its grid.
					r.theta = ratio * rotors_[0].theta;
					r.theta -= kThetaCycle * std::floor(r.theta / kThetaCycle);
					r.turnHz = ratio * rotors_[0].turnHz;
					r.topHz = laws[ks].topHz;
					r.s = r.turnHz / std::max(1.0e-9, r.topHz);
					r.target = -1.0;
				}
				else {
					stepRotor(r, rs, laws[ks], drive, gust,
					          Coupling { clutch, ratio * rotors_[0].theta, ratio * rotors_[0].turnHz });
					if (restart) {
						rest(r);
					}
					else if (retrig) {
						r.theta = 0.0;
					}
				}
			}
			const int petals = std::clamp(rs.petals, kPetalsMin, kPetalsMax);
			const double passHz = static_cast<double>(petals) * r.turnHz;
			const double turn = frac(r.theta + offset[ks]);
			if (retrig) {
				retrigAngles_[ks] = turn;
			}
			a.angle[ks] = static_cast<float>(turn);
			a.passHz[ks] = static_cast<float>(passHz);
			const RingRead now = rs.on ? ringReadOf(turn, petals, petals_[ks], passHz) : RingRead {};
			double window = now.window;
			double across = now.across;
			if (fadeLeft_ > 0) {
				// THE OLD PATTERN, RUNNING ON AT THE SAME RATE, faded out beneath the new; its position while it is the larger.
				// (UNDER RESTART at the speed it had: the stop belongs to the new pattern, not to the one fading out.)
				const double oldHz = fadeRestart_ ? fadeHz_[ks] : r.turnHz;
				const double oldPassHz = fadeRestart_ ? static_cast<double>(petals) * oldHz : passHz;
				fadeTheta_[ks] += oldHz / sampleRate_;
				const RingRead old = rs.on ? ringReadOf(frac(fadeTheta_[ks]), petals, petals_[ks], oldPassHz) : RingRead {};
				window = old.window + fade * (window - old.window);
				across = old.window > now.window ? old.across : now.across;
			}
			a.window[ks] = static_cast<float>(window);
			a.across[ks] = static_cast<float>(across);
			// THE RIGHT EAR: the same ring read Spread x a petal on (its own Petals), the same crossfade; at Spread 0 the left's.
			const double spread = std::clamp(static_cast<double>(rs.spread), 0.0, 1.0);
			if (spread > 0.0 && rs.on) {
				const double ahead = spread / static_cast<double>(petals);
				double windowR = ringReadOf(frac(turn + ahead), petals, petals_[ks], passHz).window;
				if (fadeLeft_ > 0) {
					const double oldR = ringReadOf(frac(fadeTheta_[ks] + ahead), petals, petals_[ks],
					                               fadeRestart_ ? static_cast<double>(petals) * fadeHz_[ks] : passHz).window;
					windowR = oldR + fade * (windowR - oldR);
				}
				a.windowR[ks] = static_cast<float>(windowR);
			}
			else {
				a.windowR[ks] = a.window[ks];
			}
		}
		const double spinTurn = frac(rotors_[0].theta + offset[0]);
		double spin = std::sin(kTwoPi * spinTurn);
		if (fadeLeft_ > 0) {
			const double old = std::sin(kTwoPi * frac(fadeTheta_[0]));
			spin = old + fade * (spin - old);
			--fadeLeft_;
		}
		a.spin = static_cast<float>(spin);
		a.speed = static_cast<float>(rotors_[0].s);
		if (traced_ < kRetrigTrace) {
			for (int k = 0; k < kRotors; ++k) {
				traceSpeed_[static_cast<size_t>(traced_)][static_cast<size_t>(k)] = rotors_[static_cast<size_t>(k)].s;
			}
			traceDrive_[static_cast<size_t>(traced_)] = drive;
			traceKick_[static_cast<size_t>(traced_)] = gust;
			++traced_;
		}
		a.turn = static_cast<float>(spinTurn);
		// THE CROWN: an audio-rate spinner at the heard pitch x Ratio, its window as deep as the pitch is clear.
		stepGlide();
		const double heard = heardHz();
		if (target_.crownOn && heard > 0.0) {
			// AT THE HEARD PITCH x NUM / DEN; near Nyquist the ring fades to the dry sound (smoothed, so no step), the turn
			// itself held under kCrownFadeTo x the rate where it is no longer heard.
			const double hz = heard * crownRatioOf(target_.crownNum, target_.crownDen);
			const double fadeTo = crownNyquistFadeOf(hz, sampleRate_);
			crownFade_ += (fadeTo - crownFade_) * crownFadeStep_;
			if (std::fabs(fadeTo - crownFade_) < kCrownFadeLand) {
				crownFade_ = fadeTo; // landed: exactly the dry sound past the band, exactly the full ring under it
			}
			crownHz_ = std::min(hz, kCrownFadeTo * sampleRate_);
			crownTheta_ += crownHz_ / sampleRate_;
			crownTheta_ -= std::floor(crownTheta_);
			a.crown = static_cast<float>(crownWindowOf(crownTheta_, ear_.confidence()) * crownFade_);
			a.crownFade = static_cast<float>(crownFade_);
			a.crownConfidence = static_cast<float>(ear_.confidence());
		}
		else {
			crownHz_ = 0.0;
			a.crown = 0.0f;
			a.crownConfidence = 0.0f;
			a.crownFade = static_cast<float>(crownFade_); // held while nothing is heard
		}
		a.crownAngle = static_cast<float>(crownTheta_);
		beatsHead_ += bps;
		++pending_;
		++advanced_;
	}
}

void Pinwheel::tick() noexcept {
	// THE TICK's WINDOW IS THE NEXT kTickWindow SAMPLES THE SOUND WILL READ, computed now if they are not yet.
	if (pending_ < device::kTickWindow) {
		advance(device::kTickWindow - pending_);
	}
	for (int i = 0; i < device::kTickWindow; ++i) {
		const Ahead& a = ring_[static_cast<size_t>((read_ + i) & (kRing - 1))];
		const auto si = static_cast<size_t>(i);
		for (int k = 0; k < kRotors; ++k) {
			window_[static_cast<size_t>(Out::Rotor1) + static_cast<size_t>(k)][si] = a.window[static_cast<size_t>(k)];
			windowR_[static_cast<size_t>(k)][si] = a.windowR[static_cast<size_t>(k)];
		}
		window_[static_cast<size_t>(Out::Crown)][si] = a.crown;
		window_[static_cast<size_t>(Out::Spin)][si] = a.spin;
		window_[static_cast<size_t>(Out::Speed)][si] = std::clamp(a.speed, 0.0f, 1.0f);
	}
	windowed_ = true;
}

float Pinwheel::output(size_t o) const noexcept {
	if (o >= static_cast<size_t>(Out::kCount) || !windowed_) {
		return 0.0f;
	}
	return window_[o][static_cast<size_t>(device::kTickWindow - 1)];
}

void Pinwheel::sourceWindow(size_t o, int phase, float* out) noexcept {
	const int from = std::clamp(phase, 0, device::kTickWindow - 1);
	if (o >= static_cast<size_t>(Out::kCount) || !target_.enabled) {
		std::fill(out, out + device::kTickWindow, 0.0f);
		return;
	}
	// THE REST OF THE TICK's ROTORS, computed now if they are not yet. On a host that ticks, `tick` has already computed
	// them (it tops the look-ahead up to the tick's end), so this computes nothing and the sound is as it would be.
	const int need = device::kTickWindow - from;
	if (pending_ < need) {
		advance(need - pending_);
	}
	const auto at = [&](int i) -> float {
		const Ahead& a = ring_[static_cast<size_t>((read_ + i) & (kRing - 1))];
		switch (static_cast<Out>(o)) {
		case Out::Rotor1: return a.window[0];
		case Out::Rotor2: return a.window[1];
		case Out::Rotor3: return a.window[2];
		case Out::Crown: return a.crown;
		case Out::Spin: return a.spin;
		default: return std::clamp(a.speed, 0.0f, 1.0f);
		}
	};
	for (int s = 0; s < device::kTickWindow; ++s) {
		out[s] = at(std::max(0, s - from));
	}
}

bool Pinwheel::renderWindow(size_t o, float* window, bool rightEar) const noexcept {
	if (o >= static_cast<size_t>(Out::kCount) || window == nullptr || !windowed_) {
		return false;
	}
	const bool rotor = o <= static_cast<size_t>(Out::Rotor3);
	const auto& w = rightEar && rotor ? windowR_[o - static_cast<size_t>(Out::Rotor1)] : window_[o];
	std::copy(w.begin(), w.end(), window);
	return true;
}

device::EarPair Pinwheel::outputPair(size_t o) const noexcept {
	const float left = output(o);
	if (o > static_cast<size_t>(Out::Rotor3) || !windowed_) {
		return { left, left };
	}
	return { left, windowR_[o - static_cast<size_t>(Out::Rotor1)][static_cast<size_t>(device::kTickWindow - 1)] };
}

bool Pinwheel::canTurn() const noexcept {
	// OFF: no work, the rotors held.
	if (!target_.enabled) {
		return false;
	}
	// STILL COASTING: a rotor that has not come to rest (the free law's friction brings it to exactly 0).
	for (const RotorState& r : rotors_) {
		if (r.s > 0.0) {
			return true;
		}
	}
	// BRAKED, at rest: nothing moves it.
	if (target_.brake) {
		return false;
	}
	// SOMETHING THAT TURNS A ROTOR WITH NO SOUND: the Clock's gusts, a Breeze past the friction, a Drive or a Governor.
	if (target_.feedClock && target_.gust > 0.0f) {
		return true;
	}
	if (static_cast<double>(target_.breeze) * (1.0 + kTurbulence) > kStatic) {
		return true;
	}
	for (const RotorSettings& rs : target_.rotors) {
		if (rs.drive || rs.governor > 0.0f) {
			return true;
		}
	}
	return false;
}

bool Pinwheel::holdsTail() const noexcept {
	// OFF AND FADED: nothing of its own sounds (the Post-FX lane answers for itself, in the ops).
	if (!target_.enabled && bypass_ >= 1.0) {
		return false;
	}
	// AWAKE WHILE SOMETHING CAN TURN THE ROTORS, on silence too: the picture and the outputs carry the motion. Once nothing
	// can, and they have stopped, it rests as before (no timeout).
	if (canTurn()) {
		return true;
	}
	if (repeat_.covering() && repeat_.holdsSound()) {
		return true;
	}
	return env_ > 0.0 || lineQuiet_ < kLineSamples || quiet_ < quietLimit_;
}

float Pinwheel::readLine(const std::array<float, kLineSamples>& line, double delay) const noexcept {
	// x[n - k] is line[(lineAt_ - k) & mask], lineAt_ the newest. Under a sample, a straight line from the newest (the
	// input itself at 0, exactly); past it, a four-point Hermite.
	constexpr int mask = kLineSamples - 1;
	const auto x = [&](int k) { return static_cast<double>(line[static_cast<size_t>((lineAt_ - k) & mask)]); };
	const double d = std::clamp(delay, 0.0, static_cast<double>(kLineSamples - 4));
	if (d < 1.0) {
		return static_cast<float>(x(0) + (x(1) - x(0)) * d);
	}
	const int i = static_cast<int>(d);
	const double f = d - static_cast<double>(i);
	const double xm1 = x(i - 1);
	const double x0 = x(i);
	const double x1 = x(i + 1);
	const double x2 = x(i + 2);
	const double c1 = 0.5 * (x1 - xm1);
	const double c2 = xm1 - 2.5 * x0 + 2.0 * x1 - 0.5 * x2;
	const double c3 = 0.5 * (x2 - xm1) + 1.5 * (x0 - x1);
	return static_cast<float>(((c3 * f + c2) * f + c1) * f + x0);
}

void Pinwheel::processFrames(float* left, float* right, int frames) noexcept {
	// OFF, AND THE FADE DONE: the sound itself, bit for bit, and no work. The rotors hold where they are; the rack rests
	// the outputs; the Post-FX lane after this runs on (its tail survives).
	const double bypassTo = target_.enabled ? 0.0 : 1.0;
	if (bypassTo == 1.0 && bypass_ >= 1.0) {
		quiet_ = quietLimit_;
		return;
	}
	latchSeed();
	// THE TRIG, ONE COMPARE A BLOCK: a rise is a gust.
	if (trigEdge_.step(target_.trig)) {
		kick();
	}
	const int rate = std::clamp(target_.rate, 0, static_cast<int>(device::kDivisionCount) - 1);
	const double div = device::kDivisionBeats[static_cast<size_t>(rate)];
	if (rate != clockRate_) {
		lastStep_ = static_cast<int64_t>(std::ceil(beats_ / div)) - 1;
		clockRate_ = rate;
	}
	const double spb = secondsPerBeat();
	const double beatsPerSample = 1.0 / (spb * sampleRate_);
	notes_.begin();
	dsp::RandomEventSettings poissonSettings {};
	poissonSettings.timing = dsp::EventTiming::Poisson;
	poissonSettings.rateHz = 1.0 / std::max(1.0e-6, div * spb);

	const double doppler = std::clamp(static_cast<double>(target_.doppler), 0.0, 1.0) * kDopplerSeconds * sampleRate_;
	const double air = std::clamp(static_cast<double>(target_.air), 0.0, 1.0);
	int rotorsOn = 0;
	for (const RotorSettings& r : target_.rotors) {
		rotorsOn += r.on ? 1 : 0;
	}
	// EACH EFFECT's DEPTH, scaled by the overall Depth, and whether any rotor routed to it is on: if none, or at Depth 0,
	// it is skipped, no work.
	std::array<double, kEffects> depth {};
	std::array<bool, kEffects> live {};
	const double overall = std::clamp(static_cast<double>(target_.depth), 0.0, 1.0);
	for (int e = 0; e < kEffects; ++e) {
		const EffectSettings& x = target_.effects[static_cast<size_t>(e)];
		// THE FILTER's DEPTH IS IN OCTAVES, bipolar; the others' 0..1.
		depth[static_cast<size_t>(e)] = static_cast<Effect>(e) == Effect::Filter
		                                    ? std::clamp(static_cast<double>(x.depth), -kFilterDepthOctaves, kFilterDepthOctaves) * overall
		                                    : std::clamp(static_cast<double>(x.depth), 0.0, 1.0) * overall;
		bool routed = false;
		for (int k = 0; k < kRotors; ++k) {
			routed = routed || (x.route[static_cast<size_t>(k)] && target_.rotors[static_cast<size_t>(k)].on);
		}
		live[static_cast<size_t>(e)] = routed && depth[static_cast<size_t>(e)] > 0.0;
		if (static_cast<Effect>(e) == Effect::Filter) {
			// THE FILTER IS ON WHENEVER ITS TYPE IS: a static filter with no routed rotor, moved by the petals of one.
			live[static_cast<size_t>(e)] = std::lround(x.v[set::kType]) != static_cast<long>(FilterType::Off);
		}
	}
	const EffectSettings& rep = target_.effect(Effect::Repeat);
	const EffectSettings& cr = target_.effect(Effect::Crush);
	const EffectSettings& fl = target_.effect(Effect::Filter);
	const EffectSettings& pn = target_.effect(Effect::Pan);
	const EffectSettings& gt = target_.effect(Effect::Gate);
	const bool ear = earNeeded();
	const auto filterType = static_cast<FilterType>(std::clamp(static_cast<int>(std::lround(fl.v[set::kType])), 0, 3));
	const int slice = repeatSliceOf(static_cast<int>(std::lround(rep.v[set::kSlice])), spb, sampleRate_);
	const int decimation = scopeDecimationOf(spb, sampleRate_);
	const double nyquistHz = 0.45 * sampleRate_;
	const bool hpOn = static_cast<double>(target_.hpWet) > fx::kWetHighpassLog2Min + 1.0e-6;
	hp_.set(fx::highpassAt(hpOn, std::exp2(static_cast<double>(target_.hpWet)), sampleRate_, kHpNyquistFraction));
	subThru_ = target_.subThru && hpOn;
	mix_.set(std::clamp(target_.mix, 0.0f, 1.0f));

	for (int f = 0; f < frames; ++f) {
		// THE ROTORS' NEXT SAMPLE — computed by the tick, or here on a host that does not tick them.
		if (pending_ <= 0) {
			advance(device::kTickWindow);
		}
		const Ahead a = ring_[static_cast<size_t>(read_)];
		read_ = (read_ + 1) & (kRing - 1);
		--pending_;
		lastTurn_ = a.turn;
		for (int k = 0; k < kRotors; ++k) {
			const auto ks = static_cast<size_t>(k);
			lastShape_[ks] = a.window[ks];
			lastShapeR_[ks] = a.windowR[ks];
			lastAcross_[ks] = a.across[ks];
			lastAngle_[ks] = a.angle[ks];
			lastPassHz_[ks] = a.passHz[ks];
			// THE SCOPE: the largest each window reached over its share of the bar.
			scopePeak_[ks] = std::max(scopePeak_[ks], a.window[ks]);
		}
		if (++scopeLeft_ >= decimation) {
			scopeLeft_ = 0;
			for (int k = 0; k < kRotors; ++k) {
				scope_[static_cast<size_t>(k)][scopeHead_] = scopePeak_[static_cast<size_t>(k)];
				scopePeak_[static_cast<size_t>(k)] = 0.0f;
			}
			scopeHead_ = (scopeHead_ + 1) % kScopePoints;
		}

		float xl = left[f];
		float xr = right[f];
		if (!std::isfinite(xl)) {
			xl = 0.0f;
		}
		if (!std::isfinite(xr)) {
			xr = 0.0f;
		}

		// THE WIND: the peak follower; silent under kWindSnap, exactly.
		const double peak = std::max(std::fabs(static_cast<double>(xl)), std::fabs(static_cast<double>(xr)));
		env_ += (peak - env_) * (peak > env_ ? envUp_ : envDown_);
		if (env_ < kWindSnap) {
			env_ = 0.0;
		}

		// THE PREDATOR, and Marble Run's other feeds: each is a gust.
		onsetLowL_ += (static_cast<double>(xl) - onsetLowL_) * onsetHighPassStep_;
		onsetLowR_ += (static_cast<double>(xr) - onsetLowR_) * onsetHighPassStep_;
		onsetLowL_ = std::fabs(onsetLowL_) < 1.0e-12 ? 0.0 : onsetLowL_;
		onsetLowR_ = std::fabs(onsetLowR_) < 1.0e-12 ? 0.0 : onsetLowR_;
		const float level = static_cast<float>(
		    std::max(std::fabs(static_cast<double>(xl) - onsetLowL_), std::fabs(static_cast<double>(xr) - onsetLowR_)));
		onsetFast_ = floored(onsetFast_ + (level - onsetFast_) * static_cast<float>(level > onsetFast_ ? fastUp_ : fastDown_));
		onsetSlow_ = floored(onsetSlow_ + (onsetFast_ - onsetSlow_) * static_cast<float>(onsetFast_ > onsetSlow_ ? slowStep_ : slowFall_));
		++sinceHit_;
		bool gust = false;
		if (armed_ && sinceHit_ >= minHitSamples_ && onsetFast_ > kOnsetFloor && onsetFast_ > kOnsetRatio * onsetSlow_) {
			armed_ = false;
			sinceHit_ = 0;
			++hits_;
			gust = target_.feedHits;
		}
		else if (!armed_ && onsetFast_ < kRearmRatio * onsetSlow_) {
			armed_ = true;
		}
		// THE CLOCK: a gust at every light (or at random about it, under Poisson), at its full Gust, sound or no sound. The
		// rotors turn on silence; a chop of silence is still silence.
		const int64_t step = static_cast<int64_t>(std::floor(beats_ / div));
		if (step != lastStep_) {
			lastStep_ = step;
			gust = gust || (target_.feedClock && !target_.poisson);
		}
		if (target_.feedClock && target_.poisson && poisson_.next(poissonSettings) != 0.0f) {
			gust = true;
		}
		beats_ += beatsPerSample;
		if (notes_.dueAt(f) > 0) {
			key_ = notes_.lastKey();
			gust = gust || target_.feedNotes;
			// RETRIG: the rotors' next sample snaps back to Phase (as a gust reaches their next sample).
			pendingRetrig_ = pendingRetrig_ || target_.retrig;
		}
		if (gust) {
			kick();
		}

		// THE EFFECTS, IN ORDER — Repeat (the clean sound), Crush, Filter, Gate, Pan — each by the largest window of the
		// rotors routed to it that are on.
		double wl = xl;
		double wr = xr;
		for (int e = 0; e < kEffects; ++e) {
			const auto es = static_cast<size_t>(e);
			if (!live[es]) {
				lastDrive_[es] = 0.0;
				lastDriveR_[es] = 0.0;
				if (static_cast<Effect>(e) == Effect::Pan) {
					pan_.orbitSide = 0.0; // a Pan that does not run places nothing
				}
				continue;
			}
			const EffectSettings& x = target_.effects[es];
			double shape = 0.0;
			double shapeR = 0.0; // the right ear's: the largest of its routed rotors' right-ear windows
			double across = 0.5; // where across the petal giving the shape (the routed rotor whose window is largest)
			bool any = false;
			for (int k = 0; k < kRotors; ++k) {
				if (x.route[static_cast<size_t>(k)] && target_.rotors[static_cast<size_t>(k)].on) {
					const double w = static_cast<double>(a.window[static_cast<size_t>(k)]);
					shapeR = std::max(shapeR, static_cast<double>(a.windowR[static_cast<size_t>(k)]));
					if (!any || w > shape) {
						shape = std::max(shape, w);
						across = static_cast<double>(a.across[static_cast<size_t>(k)]);
						any = true;
					}
				}
			}
			lastDrive_[es] = shape;
			lastDriveR_[es] = shapeR;
			++effectRuns_[es];
			switch (static_cast<Effect>(e)) {
			case Effect::Repeat:
				repeat_.processEars(wl, wr, shape, shapeR, slice, depth[es], sampleRate_, rep.v[set::kDecay], rep.v[set::kPitch],
				                    rep.v[set::kReverse] >= 0.5f, rep.v[set::kStutter]);
				break;
			case Effect::Crush:
				crush_.processEars(wl, wr, shape, shapeR, depth[es], cr.v[set::kBalance], cr.v[set::kJitter], cr.v[set::kTone],
				                   sampleRate_, cr.v[set::kFold], cr.v[set::kMix]);
				break;
			case Effect::Filter: {
				const double hz = keyedCutoffHzOf(filterCutoffHzOf(fl.v[set::kHz]), fl.v[set::kKey] >= 0.5f, key_);
				filter_.processEars(wl, wr, depth[es] * shape, depth[es] * shapeR, filterType, hz, fl.v[set::kReso], sampleRate_,
				                    fl.v[set::kDrive], fl.v[set::kSlope] >= 0.5f);
				break;
			}
			case Effect::Gate:
				gate_.processEars(wl, wr, shape, shapeR, depth[es], gt.v[set::kInvert] >= 0.5f, gt.v[set::kSmooth], gt.v[set::kDuck],
				                  windOf(env_), sampleRate_, gt.v[set::kHold], gt.v[set::kShape]);
				break;
			default:
				pan_.process(wl, wr, shape, depth[es], pn.v[set::kSpread], pn.v[set::kWidth], static_cast<int>(std::lround(pn.v[set::kMode])), across,
				             pn.v[set::kHaas], sampleRate_);
				break;
			}
		}

		// THE CROWN's RING, after the five: from none through AM to a true ring (`crownGainOf`), as deep as Depth x overall x
		// how clear the pitch is.
		lastCrown_ = a.crown;
		lastCrownAngle_ = a.crownAngle;
		lastCrownConfidence_ = a.crownConfidence;
		lastCrownFade_ = a.crownFade;
		if (target_.crownOn && a.crownConfidence > 0.0f) {
			const double amount = std::clamp(static_cast<double>(target_.crownDepth), 0.0, 1.0) * overall * a.crownConfidence
			                      * static_cast<double>(a.crownFade);
			const double g = crownGainOf(a.crownAngle, amount);
			lastCrownGain_ = g;
			wl *= g;
			wr *= g;
		}
		else {
			lastCrownGain_ = 1.0;
		}
		// THE EAR, on the sound as it came.
		if (ear) {
			ear_.push(0.5 * (static_cast<double>(xl) + static_cast<double>(xr)));
		}

		// AIR: a breath on each leading edge of every rotor that is on, falling over its own pass's share.
		const double own = ownLevelOf(env_);
		double breath = 0.0;
		for (int k = 0; k < kRotors; ++k) {
			const auto ks = static_cast<size_t>(k);
			if (!target_.rotors[ks].on) {
				prevShape_[ks] = 0.0f;
				continue;
			}
			if (a.window[ks] > 0.0f && prevShape_[ks] == 0.0f) {
				const double pass = a.passHz[ks] > 0.0f ? kAirShare / static_cast<double>(a.passHz[ks]) : kAirSeconds;
				breath_[ks] = 1.0;
				breathDecay_[ks] = std::exp(-1.0 / (std::min(kAirSeconds, pass) * sampleRate_));
				++breaths_;
			}
			prevShape_[ks] = a.window[ks];
			breath += breath_[ks];
			breath_[ks] *= breathDecay_[ks];
			if (breath_[ks] < 1.0e-6) {
				breath_[ks] = 0.0;
			}
		}
		if (air > 0.0 && own > 0.0 && breath > 0.0 && rotorsOn > 0) {
			const double hz = std::min(kAirHz * (1.0 + kAirRise * std::min(static_cast<double>(a.speed), 2.0)), nyquistHz);
			const LowBand bp = svfStep(airSvf_, nextNoise(), std::tan(std::numbers::pi * hz / sampleRate_), 0.7);
			const double w = air * kAirGain * own * breath / static_cast<double>(rotorsOn) * bp.band;
			wl += w;
			wr += w;
		}
		else {
			airSvf_ = {};
		}

		// AROUND YOU: the line bends it on rotor 1's turn.
		constexpr int mask = kLineSamples - 1;
		lineAt_ = (lineAt_ + 1) & mask;
		lineL_[static_cast<size_t>(lineAt_)] = static_cast<float>(wl);
		lineR_[static_cast<size_t>(lineAt_)] = static_cast<float>(wr);
		lineQuiet_ = (wl == 0.0 && wr == 0.0) ? std::min(lineQuiet_ + 1, kLineSamples) : 0;
		// AND ORBIT's FAR EAR: its interaural delay read from the same line (Doppler's delay and this one add there), then
		// the far ear dipped and into the head's shadow. A centred source (side 0) and no Doppler: the sound untouched.
		const double side = pan_.orbitSide;
		const double itd = itdMax_ * std::fabs(side);
		lastOrbitItd_ = itd;
		if (doppler > 0.0 || side != 0.0) {
			const double dop = doppler > 0.0 ? doppler * 0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(a.turn))) : 0.0;
			wl = readLine(lineL_, dop + (side > 0.0 ? itd : 0.0));
			wr = readLine(lineR_, dop + (side < 0.0 ? itd : 0.0));
		}
		if (std::lround(pn.v[set::kMode]) == static_cast<long>(PanMode::Orbit)) {
			for (int ear = 0; ear < 2; ++ear) {
				double& y = ear == 0 ? wl : wr;
				double& sh = shadow_[static_cast<size_t>(ear)];
				sh = snapped(sh + (y - sh) * shadowStep_);
				const bool far = ear == 0 ? side > 0.0 : side < 0.0;
				if (far) {
					const double u = std::fabs(side);
					y = (1.0 - kOrbitFarDip * u) * (y + kOrbitShadowShare * u * (sh - y));
				}
			}
		}
		else {
			shadow_ = {};
		}

		// HP WET, THEN MIX (or Dub).
		const float m = mix_.next();
		double dryL = xl;
		double dryR = xr;
		if (hp_.on()) {
			wl = static_cast<double>(hp_.wet(0, static_cast<float>(wl)));
			const fx::WetHighpass::Split spL = hp_.split(0, xl);
			wl += subThru_ ? static_cast<double>(spL.low) : 0.0;
			dryL = m > 0.0f ? static_cast<double>(spL.whole) : dryL;
			wr = static_cast<double>(hp_.wet(1, static_cast<float>(wr)));
			const fx::WetHighpass::Split spR = hp_.split(1, xr);
			wr += subThru_ ? static_cast<double>(spR.low) : 0.0;
			dryR = m > 0.0f ? static_cast<double>(spR.whole) : dryR;
		}
		const double dryShare = target_.dub ? 1.0 : 1.0 - static_cast<double>(m);
		float outL = static_cast<float>(dryShare * dryL + static_cast<double>(m) * wl);
		float outR = static_cast<float>(dryShare * dryR + static_cast<double>(m) * wr);
		// ENABLED's CROSSFADE: toward the sound itself while Off, back while On; engaged and settled, untouched.
		if (bypass_ != bypassTo || bypassTo != 0.0) {
			bypass_ = bypassTo > bypass_ ? std::min(bypassTo, bypass_ + bypassStep_) : std::max(bypassTo, bypass_ - bypassStep_);
			if (bypass_ >= 1.0) {
				outL = xl;
				outR = xr;
			}
			else if (bypass_ > 0.0) {
				outL = static_cast<float>(outL + bypass_ * (static_cast<double>(xl) - outL));
				outR = static_cast<float>(outR + bypass_ * (static_cast<double>(xr) - outR));
			}
		}
		left[f] = outL;
		right[f] = outR;
		quiet_ = (outL != 0.0f || outR != 0.0f) ? 0 : std::min(quiet_ + 1, quietLimit_);
	}
	notes_.end(frames);
	publish();
}

void Pinwheel::publish() noexcept {
	if (sink_.publish == nullptr) {
		return;
	}
	std::array<float, static_cast<size_t>(Reading::kCount)> v {};
	v[static_cast<size_t>(Reading::Wind)] = static_cast<float>(drive_);
	v[static_cast<size_t>(Reading::GustSeq)] = static_cast<float>(gusts_ % 65536u);
	v[static_cast<size_t>(Reading::SecondsPerBeat)] = static_cast<float>(secondsPerBeat());
	v[static_cast<size_t>(Reading::HaveTempo)] = clock_.haveTempo() ? 1.0f : 0.0f;
	const Ahead& last = ring_[static_cast<size_t>((read_ - 1) & (kRing - 1))];
	v[static_cast<size_t>(Reading::PitchHz)] = static_cast<float>(ear_.hz());
	v[static_cast<size_t>(Reading::PitchConfidence)] = static_cast<float>(ear_.confidence());
	v[static_cast<size_t>(Reading::CrownAngle)] = target_.crownOn ? last.crownAngle : 0.0f;
	v[static_cast<size_t>(Reading::CrownWindow)] = target_.crownOn ? last.crown : 0.0f;
	for (int k = 0; k < kRotors; ++k) {
		const RotorSettings& rs = target_.rotors[static_cast<size_t>(k)];
		const RotorState& r = rotors_[static_cast<size_t>(k)];
		const bool own = k == 0 || rs.clutch < 1.0f; // a rotor whose own law is heard: a governor and a ladder of its own
		v[rotorReading(k, RotorReading::Angle)] = last.angle[static_cast<size_t>(k)];
		v[rotorReading(k, RotorReading::Shape)] = last.window[static_cast<size_t>(k)];
		v[rotorReading(k, RotorReading::Speed)] = static_cast<float>(r.s);
		v[rotorReading(k, RotorReading::Target)] = own ? static_cast<float>(r.target) : -1.0f;
		v[rotorReading(k, RotorReading::Rung)] = own && rs.steps && rs.governor > 0.0f ? static_cast<float>(r.rung) : -1.0f;
		v[rotorReading(k, RotorReading::TopHz)] = static_cast<float>(r.topHz);
		v[rotorReading(k, RotorReading::TurnHz)] = static_cast<float>(r.turnHz);
		// THE SCOPE, oldest first.
		for (size_t i = 0; i < kScopePoints; ++i) {
			v[scopeReading(k, i)] = scope_[static_cast<size_t>(k)][(scopeHead_ + i) % kScopePoints];
		}
	}
	sink_.publish(sink_.context, v.data(), v.size());
}

void Pinwheel::processStereo(float* left, float* right, int frames) noexcept {
	if (left == right) {
		processMono(left, frames);
		return;
	}
	processFrames(left, right, frames);
}

void Pinwheel::processMono(float* mono, int frames) noexcept {
	// THE MONO ROAD IS THE STEREO ROAD's LEFT, sample for sample: a Pan petal's throw reaches the left from the right.
	for (int at = 0; at < frames; at += kMonoChunk) {
		const int n = std::min(kMonoChunk, frames - at);
		std::copy(mono + at, mono + at + n, monoRight_.begin());
		processFrames(mono + at, monoRight_.data(), n);
	}
}

//--------------------------------------------------------------------------------------------------//
// THE OPS TABLES — what the registry holds.                                                         //
//--------------------------------------------------------------------------------------------------//

namespace {

bool formatText(size_t control, double value, const device::TextView& view, char* out, size_t size) {
	const auto say = [&](const char* text) {
		std::snprintf(out, size, "%s", text);
		return true;
	};
	const auto reading = [&](Reading r, float otherwise) {
		const auto i = static_cast<size_t>(r);
		if (view.reading == nullptr || view.readingCount == nullptr || view.readingCount(view.host) <= i) {
			return otherwise;
		}
		const float v = view.reading(view.host, i);
		return std::isfinite(v) ? v : otherwise;
	};
	const auto field = [&](Param p, float otherwise) {
		return view.field != nullptr ? view.field(view.host, static_cast<size_t>(p)) : otherwise;
	};
	// A ROTOR's TOP (the grid, then Hz) and DRAG (in time: how long it coasts from Top to a stop at its own Mass).
	for (int k = 0; k < kRotors; ++k) {
		if (static_cast<int>(control) == rotorParamIndex(k, RField::Top)) {
			const double rate = topRateOf(static_cast<float>(value));
			const bool tempo = reading(Reading::HaveTempo, 0.0f) >= 0.5f;
			if (tempo && rate <= kTopGridMax) {
				return say(kTopGridNames[static_cast<size_t>(std::lround(rate - kTopRateMin))]);
			}
			const double spb = std::max(1.0e-3, static_cast<double>(reading(Reading::SecondsPerBeat, static_cast<float>(kFallbackSecondsPerBeat))));
			const double hz = std::exp2(rate) / spb;
			std::snprintf(out, size, hz < 10.0 ? "%.2f Hz" : (hz < 100.0 ? "%.1f Hz" : "%.0f Hz"), hz);
			return true;
		}
		if (static_cast<int>(control) == rotorParamIndex(k, RField::Drag)) {
			const auto mass = static_cast<Param>(rotorParamIndex(k, RField::Mass));
			const double coast = coastSecondsOf(massOf(field(mass, static_cast<float>(kMassLog2Default))), dragOf(static_cast<float>(value)));
			std::snprintf(out, size, coast < 10.0 ? "%.2fs" : "%.0fs", coast);
			return true;
		}
	}
	switch (static_cast<Param>(control)) {
	case Param::FilterHz: {
		const double hz = filterCutoffHzOf(static_cast<float>(value));
		std::snprintf(out, size, hz < 1000.0 ? "%.0f Hz" : (hz < 10000.0 ? "%.2f kHz" : "%.1f kHz"), hz < 1000.0 ? hz : hz / 1000.0);
		return true;
	}
	case Param::GateDepth: {
		// GATE IN dB: how far down a whole petal cuts at this Depth.
		if (value >= 1.0) {
			return say("-inf dB");
		}
		std::snprintf(out, size, "%.0f dB", 20.0 * std::log10(1.0 - std::max(0.0, value)));
		return true;
	}
	case Param::BrakeTime: {
		const double t = brakeSecondsOf(static_cast<float>(value));
		std::snprintf(out, size, t < 1.0 ? "%.0f ms" : "%.2f s", t < 1.0 ? 1000.0 * t : t);
		return true;
	}
	case Param::RepeatPitch: {
		std::snprintf(out, size, "%+.1f st", std::clamp(value, -12.0, 12.0));
		return true;
	}
	case Param::Phase: {
		std::snprintf(out, size, "%.0f\u00b0", 360.0 * std::clamp(value, 0.0, 1.0));
		return true;
	}
	case Param::FilterDepth: {
		std::snprintf(out, size, "%+.1f oct", std::clamp(value, -kFilterDepthOctaves, kFilterDepthOctaves));
		return true;
	}
	case Param::GateHold:
	case Param::PanHaas: {
		if (value <= 0.0) {
			return say("Off");
		}
		const double most = static_cast<Param>(control) == Param::GateHold ? kGateHoldSeconds : kHaasSeconds;
		const double ms = 1000.0 * std::clamp(value, 0.0, 1.0) * most;
		std::snprintf(out, size, ms < 10.0 ? "%.1f ms" : "%.0f ms", ms);
		return true;
	}
	case Param::GateSmooth: {
		if (value <= 0.0) {
			return say("Off");
		}
		std::snprintf(out, size, "%.1f ms", 1000.0 * std::clamp(value, 0.0, 1.0) * kGateSmoothSeconds);
		return true;
	}
	case Param::CrushTone: {
		if (value >= 1.0) {
			return say("Open");
		}
		const double hz = crushToneHzOf(static_cast<float>(value));
		std::snprintf(out, size, hz < 1000.0 ? "%.0f Hz" : "%.1f kHz", hz < 1000.0 ? hz : hz / 1000.0);
		return true;
	}
	case Param::HpWet: return value <= fx::kWetHighpassLog2Min + 1.0e-6 ? say("Off") : false;
	default: return false;
	}
}

} // namespace

const device::TextOps kTextOps { .format = &formatText };

} // namespace feathers::fx::pinwheel
