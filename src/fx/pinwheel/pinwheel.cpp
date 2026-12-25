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
// listen, a gust is queued for the rotors' next sample, the spinners act in turn, the air breathes on each leading edge,
// and the line bends it. See `pinwheel_types.h`.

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
// WHAT A PETAL DOES.                                                                                //
//--------------------------------------------------------------------------------------------------//

void FilterDoes::process(double& l, double& r, double shape, const SpinnerSettings& s, const Settings& all,
                         double sampleRate) noexcept {
	// A RESONANT LOWPASS closing as the petal covers (the EFFECTS row's Cutoff and Reso), the sound blended into it: an open
	// petal is the sound itself.
	const double hz = std::min(shadeHzOf(shape, s.depth, all.filterCutoff), 0.45 * sampleRate);
	const double g = std::tan(std::numbers::pi * hz / sampleRate);
	const double k = shadeDampingOf(all.filterReso);
	const double blend = shadeBlendOf(shape, s.depth);
	const LowBand a = svfStep(svf[0], l, g, k);
	const LowBand b = svfStep(svf[1], r, g, k);
	l += blend * (a.low - l);
	r += blend * (b.low - r);
}

void PanDoes::process(double& l, double& r, double shape, const SpinnerSettings& s, const Settings& all) noexcept {
	// EACH PASS THROWS THE OTHER WAY: the side flips on every leading edge.
	if (shape > 0.0 && !covering) {
		dir = -dir;
	}
	covering = shape > 0.0;
	const double p = dir * std::clamp(static_cast<double>(s.depth), 0.0, 1.0) * shape
	                 * std::clamp(static_cast<double>(all.panSpread), 0.0, 1.0);
	if (p == 0.0) {
		return;
	}
	const PanGains g = panGainsOf(p);
	const double m = 0.5 * (l + r);
	const double fl = l + g.fold * (m - l);
	const double fr = r + g.fold * (m - r);
	l = g.left * fl;
	r = g.right * fr;
}

void CrushDoes::process(double& l, double& r, double shape, const SpinnerSettings& s, const Settings& all) noexcept {
	const double a = std::clamp(static_cast<double>(s.depth), 0.0, 1.0) * shape;
	if (a <= 0.0) {
		left = 0;
		return;
	}
	if (--left <= 0) {
		// THE EFFECTS ROW's BALANCE: how much of the amount is bits, how much rate.
		left = crushHoldOf(a * crushRateShareOf(all.crushBalance));
		// NO BIT REDUCTION ASKED (the balance all rate): the held value is the sound as it came, not on any grid.
		const double bits = a * crushBitsShareOf(all.crushBalance);
		const double step = crushStepOf(bits);
		heldL = bits > 0.0 ? step * std::round(l / step) : l;
		heldR = bits > 0.0 ? step * std::round(r / step) : r;
	}
	const double blend = std::min(1.0, kCrushBlend * a);
	l += blend * (heldL - l);
	r += blend * (heldR - r);
}

void RepeatDoes::reset() noexcept {
	lineL.fill(0.0f);
	lineR.fill(0.0f);
	write = 0;
	start = 0;
	t = 0;
	slice = 1;
	covering = false;
	quiet = kRepeatLine;
}

void RepeatDoes::process(double& l, double& r, double shape, int sliceSamples, const SpinnerSettings& s,
                         double sampleRate) noexcept {
	constexpr int mask = kRepeatLine - 1;
	write = (write + 1) & mask;
	lineL[static_cast<size_t>(write)] = static_cast<float>(l);
	lineR[static_cast<size_t>(write)] = static_cast<float>(r);
	quiet = (l == 0.0 && r == 0.0) ? std::min(quiet + 1, kRepeatLine) : 0;
	// A LEADING EDGE, or a slice held past half the line, starts a slice where the sound is now.
	if (shape > 0.0 && (!covering || t >= kRepeatHold)) {
		start = write;
		t = 0;
		slice = std::max(2, sliceSamples);
	}
	covering = shape > 0.0;
	if (!covering) {
		return;
	}
	const int i = t % slice;
	const auto at = [&](const std::array<float, kRepeatLine>& line, int k) {
		return static_cast<double>(line[static_cast<size_t>((start + k) & mask)]);
	};
	double repL = at(lineL, i);
	double repR = at(lineR, i);
	// THE SEAM: past the first loop, the first kRepeatSeamSeconds of each fade in from where the slice would have gone on.
	const int seam = std::max(1, static_cast<int>(std::lround(kRepeatSeamSeconds * sampleRate)));
	if (t >= slice && i < seam) {
		const double u = static_cast<double>(i + 1) / static_cast<double>(seam);
		repL = at(lineL, slice + i) + u * (repL - at(lineL, slice + i));
		repR = at(lineR, slice + i) + u * (repR - at(lineR, slice + i));
	}
	++t;
	lastRoll = repL;
	const double mixIn = std::clamp(static_cast<double>(s.depth), 0.0, 1.0) * shape;
	l += mixIn * (repL - l);
	r += mixIn * (repR - r);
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
	minHitSamples_ = static_cast<uint64_t>(std::max(1L, std::lround(kMinHitSeconds * sampleRate_)));
	quietLimit_ = static_cast<uint64_t>(std::lround(kQuietSeconds * sampleRate_));
	poisson_.setSampleRate(sampleRate_);
	mix_.prepare(sampleRate_);
	reset();
}

void Pinwheel::reset() noexcept {
	main_ = {};
	free_ = {};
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
	for (int k = 0; k < kSpinners; ++k) {
		filter_[static_cast<size_t>(k)].reset();
		pan_[static_cast<size_t>(k)].reset();
		crush_[static_cast<size_t>(k)].reset();
		repeat_[static_cast<size_t>(k)].reset();
	}
	prevShape_ = {};
	breath_ = {};
	breathDecay_ = {};
	airSvf_ = {};
	lineL_.fill(0.0f);
	lineR_.fill(0.0f);
	lineAt_ = 0;
	lineQuiet_ = kLineSamples;
	hp_.reset();
	mix_.reset();
	notes_.reset();
	key_ = -1;
	quiet_ = quietLimit_;
	seedLatched_ = -1;
	lastTurn_ = 0.0;
	lastShape_ = {};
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

Pinwheel::RotorLaw Pinwheel::mainLaw() const noexcept {
	return { massOf(target_.mass), dragOf(target_.drag), topHzOf(target_.topRate, secondsPerBeat(), target_.track, key_) };
}

Pinwheel::RotorLaw Pinwheel::freeLaw(int k) const noexcept {
	// A FREE ROTOR IS THE MAIN ONE SHIFTED (OWLTT's linked globals, 0.5 neutral).
	const SpinnerSettings& sp = target_.spinners[static_cast<size_t>(k)];
	const RotorLaw m = mainLaw();
	return { std::clamp(m.mass * offsetScaleOf(sp.massOff), 1.0e-3, 64.0), dragOf(offsetDragOf(target_.drag, sp.dragOff)),
	         std::min(m.topHz * offsetScaleOf(sp.topOff), kMaxTurnHz) };
}

void Pinwheel::stepRotor(RotorState& r, const RotorLaw& law, double drive, double kick) noexcept {
	// ONE SAMPLE OF ONE ROTOR: the free law, the governor's pull and phase, the brake.
	const double dt = 1.0 / sampleRate_;
	const double g = std::clamp(static_cast<double>(target_.governor), 0.0, 1.0);
	if (target_.brake) {
		r.s -= (kBrake + 2.0 * r.s) / law.mass * dt;
		r.target = -1.0;
	}
	else {
		double accel = freeAccelOf(r.s, drive, law.c, law.mass);
		if (g > 0.0) {
			const double spb = secondsPerBeat();
			const int rate = std::clamp(target_.rate, 0, static_cast<int>(device::kDivisionCount) - 1);
			double div = device::kDivisionBeats[static_cast<size_t>(rate)];
			if (target_.steps) {
				r.rung = rungOf(freeSpeedOf(drive, law.c) * law.topHz, r.rung, law.topHz, spb, target_.triplet);
				div = stepBeatsOf(r.rung, target_.triplet);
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
		r.s += accel * dt + kick / law.mass;
	}
	r.s = std::clamp(r.s, 0.0, kMaxSpeed);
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
	const RotorLaw main = mainLaw();
	std::array<RotorLaw, kSpinners> laws {};
	for (int k = 0; k < kSpinners; ++k) {
		laws[static_cast<size_t>(k)] = freeLaw(k);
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
		const double gust = target_.brake ? 0.0 : pendingGust_;
		pendingGust_ = 0.0;
		stepRotor(main_, main, drive, gust);
		Ahead& a = ring_[static_cast<size_t>((read_ + pending_) & (kRing - 1))];
		for (int k = 0; k < kSpinners; ++k) {
			const SpinnerSettings& sp = target_.spinners[static_cast<size_t>(k)];
			const auto ks = static_cast<size_t>(k);
			const bool free = static_cast<Rotor>(sp.rotor) == Rotor::Free;
			if (sp.on && free) {
				stepRotor(free_[ks], laws[ks], drive, gust);
			}
			if (!sp.on) {
				a.shape[ks] = 0.0f;
				a.passHz[ks] = 0.0f;
				continue;
			}
			const double petals = static_cast<double>(std::clamp(sp.petals, kPetalsMin, kPetalsMax));
			const double ratio = ratioOf(sp.ratio);
			// A GEARED RING turns at Ratio x the main rotor's turns (kept modulo 12, so continuous); a Free one on its own.
			const double phase = free ? frac(petals * free_[ks].theta) : frac(petals * ratio * main_.theta);
			const double passHz = petals * (free ? free_[ks].turnHz : ratio * main_.turnHz);
			const double width = petalWidthOf(sp.width);
			a.shape[ks] = static_cast<float>(petalShapeOf(phase, width, sp.edge, passHz));
			a.passHz[ks] = static_cast<float>(passHz);
			a.phase[ks] = static_cast<float>(phase);
		}
		a.spin = static_cast<float>(std::sin(kTwoPi * frac(main_.theta)));
		a.speed = static_cast<float>(main_.s);
		a.turn = static_cast<float>(frac(main_.theta));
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
		for (int k = 0; k < kSpinners; ++k) {
			window_[static_cast<size_t>(Out::Spinner1) + static_cast<size_t>(k)][si] = a.shape[static_cast<size_t>(k)];
		}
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

bool Pinwheel::renderWindow(size_t o, float* window) const noexcept {
	if (o >= static_cast<size_t>(Out::kCount) || window == nullptr || !windowed_) {
		return false;
	}
	std::copy(window_[o].begin(), window_[o].end(), window);
	return true;
}

bool Pinwheel::holdsTail() const noexcept {
	for (const RepeatDoes& r : repeat_) {
		if (r.covering && r.holdsSound()) {
			return true;
		}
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
	// THE REPEAT SLICE, on the grid (the EFFECTS row's), every spinner on Repeat.
	const int slice = repeatSliceOf(target_.repeatSlice, spb, sampleRate_);
	int spinnersOn = 0;
	for (const SpinnerSettings& sp : target_.spinners) {
		spinnersOn += sp.on ? 1 : 0;
	}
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
		const bool sounding = env_ > kClockFloor;
		const int64_t step = static_cast<int64_t>(std::floor(beats_ / div));
		if (step != lastStep_) {
			lastStep_ = step;
			gust = gust || (target_.feedClock && !target_.poisson && sounding);
		}
		if (target_.feedClock && target_.poisson && poisson_.next(poissonSettings) != 0.0f && sounding) {
			gust = true;
		}
		beats_ += beatsPerSample;
		if (notes_.dueAt(f) > 0) {
			key_ = notes_.lastKey();
			gust = gust || target_.feedNotes;
		}
		if (gust) {
			kick();
		}

		// THE SPINNERS, IN TURN, each on what the one before left.
		double wl = xl;
		double wr = xr;
		const double own = ownLevelOf(env_);
		double breath = 0.0;
		for (int k = 0; k < kSpinners; ++k) {
			const auto ks = static_cast<size_t>(k);
			const SpinnerSettings& sp = target_.spinners[ks];
			const double shape = a.shape[ks];
			lastShape_[ks] = shape;
			lastPhase_[ks] = a.phase[ks];
			lastPassHz_[ks] = a.passHz[ks];
			if (!sp.on) {
				prevShape_[ks] = 0.0f;
				continue;
			}
			switch (static_cast<Does>(sp.does)) {
			case Does::Gate: {
				const double g = gateGainOf(shape, sp.depth, target_.gateFloor);
				wl *= g;
				wr *= g;
				break;
			}
			case Does::Filter: filter_[ks].process(wl, wr, shape, sp, target_, sampleRate_); break;
			case Does::Pan: pan_[ks].process(wl, wr, shape, sp, target_); break;
			case Does::Crush: crush_[ks].process(wl, wr, shape, sp, target_); break;
			default: repeat_[ks].process(wl, wr, shape, slice, sp, sampleRate_); break;
			}
			// AIR: a breath on each leading edge, falling over its own pass's share.
			if (shape > 0.0 && prevShape_[ks] == 0.0f) {
				const double pass = a.passHz[ks] > 0.0f ? kAirShare / static_cast<double>(a.passHz[ks]) : kAirSeconds;
				breath_[ks] = 1.0;
				breathDecay_[ks] = std::exp(-1.0 / (std::min(kAirSeconds, pass) * sampleRate_));
				++breaths_;
			}
			prevShape_[ks] = a.shape[ks];
			breath += breath_[ks];
			breath_[ks] *= breathDecay_[ks];
			if (breath_[ks] < 1.0e-6) {
				breath_[ks] = 0.0;
			}
		}
		if (air > 0.0 && own > 0.0 && breath > 0.0 && spinnersOn > 0) {
			const double hz = std::min(kAirHz * (1.0 + kAirRise * std::min(static_cast<double>(a.speed), 2.0)), nyquistHz);
			const LowBand bp = svfStep(airSvf_, nextNoise(), std::tan(std::numbers::pi * hz / sampleRate_), 0.7);
			const double w = air * kAirGain * own * breath / static_cast<double>(spinnersOn) * bp.band;
			wl += w;
			wr += w;
		}
		else {
			airSvf_ = {};
		}

		// AROUND YOU: the line bends it on the main turn.
		constexpr int mask = kLineSamples - 1;
		lineAt_ = (lineAt_ + 1) & mask;
		lineL_[static_cast<size_t>(lineAt_)] = static_cast<float>(wl);
		lineR_[static_cast<size_t>(lineAt_)] = static_cast<float>(wr);
		lineQuiet_ = (wl == 0.0 && wr == 0.0) ? std::min(lineQuiet_ + 1, kLineSamples) : 0;
		if (doppler > 0.0) {
			const double dop = doppler * 0.5 * (1.0 - std::cos(kTwoPi * static_cast<double>(a.turn)));
			wl = readLine(lineL_, dop);
			wr = readLine(lineR_, dop);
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
		const float outL = static_cast<float>(dryShare * dryL + static_cast<double>(m) * wl);
		const float outR = static_cast<float>(dryShare * dryR + static_cast<double>(m) * wr);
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
	const bool laddered = target_.steps && target_.governor > 0.0f;
	v[static_cast<size_t>(Reading::Theta)] = static_cast<float>(main_.theta);
	v[static_cast<size_t>(Reading::Speed)] = static_cast<float>(main_.s);
	v[static_cast<size_t>(Reading::Target)] = static_cast<float>(main_.target);
	v[static_cast<size_t>(Reading::Wind)] = static_cast<float>(drive_);
	v[static_cast<size_t>(Reading::Rung)] = laddered ? static_cast<float>(main_.rung) : -1.0f;
	v[static_cast<size_t>(Reading::TopHz)] = static_cast<float>(mainLaw().topHz);
	v[static_cast<size_t>(Reading::TurnHz)] = static_cast<float>(main_.turnHz);
	v[static_cast<size_t>(Reading::SecondsPerBeat)] = static_cast<float>(secondsPerBeat());
	v[static_cast<size_t>(Reading::GustSeq)] = static_cast<float>(gusts_ % 65536u);
	v[static_cast<size_t>(Reading::HaveTempo)] = clock_.haveTempo() ? 1.0f : 0.0f;
	const Ahead& last = ring_[static_cast<size_t>((read_ - 1) & (kRing - 1))];
	for (int k = 0; k < kSpinners; ++k) {
		const SpinnerSettings& sp = target_.spinners[static_cast<size_t>(k)];
		const bool free = static_cast<Rotor>(sp.rotor) == Rotor::Free;
		const RotorState& r = free ? free_[static_cast<size_t>(k)] : main_;
		const double turns = free ? r.theta : ratioOf(sp.ratio) * main_.theta;
		v[spinnerReading(k, SpinnerReading::Angle)] = static_cast<float>(frac(turns));
		v[spinnerReading(k, SpinnerReading::Shape)] = last.shape[static_cast<size_t>(k)];
		v[spinnerReading(k, SpinnerReading::Speed)] = static_cast<float>(r.s);
		v[spinnerReading(k, SpinnerReading::Rung)] = laddered ? static_cast<float>(r.rung) : -1.0f;
		v[spinnerReading(k, SpinnerReading::TurnHz)] = static_cast<float>(free ? r.turnHz : ratioOf(sp.ratio) * main_.turnHz);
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

struct OpsPinwheel {
	Pinwheel engine {};
	Settings state {};

	void setFields(const float* fields, size_t fieldsPresent) {
		Row row {};
		const size_t take = std::min(fieldsPresent, row.size());
		for (size_t i = 0; i < take; ++i) {
			row[i] = fields[i];
		}
		state = stateOf(row, take).settings;
		engine.setTarget(state);
	}
};

OpsPinwheel* asWheel(void* storage) noexcept {
	return static_cast<OpsPinwheel*>(storage);
}
const OpsPinwheel* asWheel(const void* storage) noexcept {
	return static_cast<const OpsPinwheel*>(storage);
}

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
	switch (static_cast<Param>(control)) {
	case Param::Top: {
		// ON THE GRID, ITS STEP (with a tempo); PAST IT, OR WITH NO TEMPO, ITS HZ.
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
	case Param::HpWet: return value <= fx::kWetHighpassLog2Min + 1.0e-6 ? say("Off") : false;
	default: return false;
	}
}

} // namespace

const device::AudioOps kAudioOps {
	.stateBytes = sizeof(OpsPinwheel),
	.stateAlign = alignof(OpsPinwheel),
	.construct = [](void* storage) { new (storage) OpsPinwheel {}; },
	.destruct = [](void* storage) { asWheel(storage)->~OpsPinwheel(); },
	.prepare = [](void* storage, double sampleRate, int) { asWheel(storage)->engine.prepare(sampleRate); },
	.reset = [](void* storage) { asWheel(storage)->engine.reset(); },
	.setFields = [](void* storage, const float* fields, size_t fieldsPresent) {
		asWheel(storage)->setFields(fields, fieldsPresent);
	},
	.processStereo = [](void* storage, float* left, float* right, int frames) {
		asWheel(storage)->engine.processStereo(left, right, frames);
	},
	.processMono = [](void* storage, float* mono, int frames) { asWheel(storage)->engine.processMono(mono, frames); },
	.setNoteContext = [](void* storage, const device::NoteContext& note) { asWheel(storage)->engine.setTickPhase(note.tickPhase); },
	.setTransportClock = [](void* storage, const device::TransportClock& clock) {
		asWheel(storage)->engine.setTransportClock(clock);
	},
	.setReadingsSink = [](void* storage, device::ReadingsSink sink) { asWheel(storage)->engine.setReadingsSink(sink); },
	.holdsTail = [](const void* storage) { return asWheel(storage)->engine.holdsTail(); },
};

const device::ModOps kModOps {
	.stateBytes = sizeof(OpsPinwheel),
	.stateAlign = alignof(OpsPinwheel),
	.construct = [](void* storage) { kAudioOps.construct(storage); },
	.destruct = [](void* storage) { kAudioOps.destruct(storage); },
	.prepare = [](void* storage, double sampleRate) { asWheel(storage)->engine.prepare(sampleRate); },
	.reset = [](void* storage) { asWheel(storage)->engine.reset(); },
	.setFields = [](void* storage, const float* fields, size_t fieldsPresent) {
		asWheel(storage)->setFields(fields, fieldsPresent);
	},
	.blockSamples = static_cast<size_t>(device::kTickWindow),
	.tick = [](void* storage, const device::ModTickContext&) { asWheel(storage)->engine.tick(); },
	.outputAt = [](const void* storage, size_t output) { return asWheel(storage)->engine.output(output); },
	// NO PLAYHEAD: the picture draws the flower from the readings.
	.playhead = nullptr,
	// THE TICK AS A CURVE: the very samples the sound is shaped by (`Pinwheel::tick`).
	.renderWindow = [](const void* storage, size_t output, bool forNote, int32_t, int16_t, int16_t, bool, float* window) {
		return !forNote && asWheel(storage)->engine.renderWindow(output, window);
	},
};

const device::TextOps kTextOps { .format = &formatText };

const device::NoteOps kNoteOps {
	.stateBytes = sizeof(OpsPinwheel),
	.stateAlign = alignof(OpsPinwheel),
	.construct = [](void* storage) { new (storage) OpsPinwheel {}; },
	.destruct = [](void* storage) { asWheel(storage)->~OpsPinwheel(); },
	.prepare = [](void* storage, double sampleRate) { asWheel(storage)->engine.prepare(sampleRate); },
	.setFields = [](void* storage, const float* fields, size_t fieldsPresent) {
		asWheel(storage)->setFields(fields, fieldsPresent);
	},
	// **A LISTENER, SO A PASS-THROUGH** (Marble Run's): every note goes on down the chain as it came; with Notes or Track
	// on, its onsets are queued for the next process call.
	.processNotes =
	    [](void* storage, const device::NoteEvent* in, size_t inCount, device::NoteEvent* out, size_t outCapacity,
	       size_t* outCount) {
		    const size_t n = std::min(inCount, outCapacity);
		    std::copy(in, in + n, out);
		    *outCount = n;
		    asWheel(storage)->engine.queueNotes(in, n);
	    },
	.listensOnly = true,
	.active = [](const void* storage) {
		const Settings& t = asWheel(storage)->engine.target();
		return t.feedNotes || t.track;
	},
};

} // namespace feathers::fx::pinwheel
