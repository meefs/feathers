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


// THE WINDMILL's RENDER: the rotor runs AHEAD of the sound, in a ring — the mod road's tick computes the next tick's
// samples of it (or the sound does, on a host that does not tick it), and the sound reads them back one by one. So the
// curve the tick publishes is the curve that cut the sound. Every sample the wind follower and the predator listen, a
// gust is queued for the rotor's next sample, the sails cut the sound (a gate, or a resonant lowpass), the mill's own
// sounds are added, and the line circles and bends it. See `windmill_types.h`.

#include "fx/windmill/windmill.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <new>
#include <numbers>

namespace feathers::fx::windmill {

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

/// ONE STEP OF A TPT STATE-VARIABLE FILTER; returns { low, band }.
struct LowBand {
	double low = 0.0;
	double band = 0.0;
};
LowBand svfStep(double& ic1, double& ic2, double x, double g, double k) {
	const double a1 = 1.0 / (1.0 + g * (g + k));
	const double a2 = g * a1;
	const double a3 = g * a2;
	const double v3 = x - ic2;
	const double v1 = a1 * ic1 + a2 * v3;
	const double v2 = ic2 + a2 * ic1 + a3 * v3;
	ic1 = snapped(2.0 * v1 - ic1);
	ic2 = snapped(2.0 * v2 - ic2);
	return { v2, v1 };
}

} // namespace

void Windmill::prepare(double sampleRate) noexcept {
	sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
	envUp_ = stepFor(kWindAttackSeconds, sampleRate_);
	envDown_ = stepFor(kWindReleaseSeconds, sampleRate_);
	onsetHighPassStep_ = 1.0 - std::exp(-kTwoPi * kOnsetHighPassHz / sampleRate_);
	fastUp_ = stepFor(kOnsetFastSeconds, sampleRate_);
	fastDown_ = stepFor(kOnsetFastFallSeconds, sampleRate_);
	slowStep_ = stepFor(kOnsetSlowSeconds, sampleRate_);
	slowFall_ = stepFor(kOnsetSlowFallSeconds, sampleRate_);
	minHitSamples_ = static_cast<uint64_t>(std::max(1L, std::lround(kMinHitSeconds * sampleRate_)));
	shadowStep_ = 1.0 - std::exp(-kTwoPi * kShadowHz / sampleRate_);
	quietLimit_ = static_cast<uint64_t>(std::lround(kQuietSeconds * sampleRate_));
	poisson_.setSampleRate(sampleRate_);
	mix_.prepare(sampleRate_);
	reset();
}

void Windmill::reset() noexcept {
	s_ = 0.0;
	passFrac_ = 0.0;
	turn_ = 0.0;
	beatsHead_ = 0.0;
	beats_ = 0.0;
	drive_ = 0.0;
	turb_ = 0.0;
	turbTo_ = 0.0;
	turbLeft_ = 0;
	rung_ = 0;
	pendingKick_ = 0.0;
	targetSpeed_ = -1.0;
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
	shadeSvf_ = {};
	lineL_.fill(0.0f);
	lineR_.fill(0.0f);
	lineAt_ = 0;
	lineQuiet_ = kLineSamples;
	shadow_ = {};
	whooshSvf_ = {};
	groanSvf_ = {};
	knockRe_ = knockIm_ = 0.0;
	knockOn_ = false;
	lastTooth_ = -1;
	hp_.reset();
	mix_.reset();
	notes_.reset();
	key_ = -1;
	quiet_ = quietLimit_;
	seedLatched_ = -1;
	lastShape_ = 0.0;
	lastPassHz_ = 0.0;
}

void Windmill::setTransportClock(const device::TransportClock& clock) noexcept {
	clock_ = clock;
	// A STOPPED TRANSPORT's POSITION STANDS STILL, and a rotor that took it would be held to one place on the grid:
	// the song's beat is taken only while it plays, and the mill counts its own otherwise.
	if (!clock.playing || !clock.havePositionBeats()) {
		return;
	}
	// THE SONG's BEAT AT THE RING's HEAD: the block starts at the read end, and the ring runs `pending_` samples past it.
	// The rotor keeps its own count while it agrees (it advances ahead of the block), and takes the song's on a jump.
	const double bps = 1.0 / (secondsPerBeat() * sampleRate_);
	const double head = clock.songPositionBeats + static_cast<double>(pending_) * bps;
	if (std::fabs(head - beatsHead_) > 0.05) {
		beatsHead_ = head;
	}
	beats_ = clock.songPositionBeats;
}

double Windmill::nextUnit() noexcept {
	rng_ ^= rng_ << 13;
	rng_ ^= rng_ >> 7;
	rng_ ^= rng_ << 17;
	return static_cast<double>(rng_ >> 11) * (1.0 / 9007199254740992.0);
}

double Windmill::nextNoise() noexcept {
	noiseRng_ ^= noiseRng_ << 13;
	noiseRng_ ^= noiseRng_ >> 7;
	noiseRng_ ^= noiseRng_ << 17;
	return static_cast<double>(noiseRng_ >> 11) * (2.0 / 9007199254740992.0) - 1.0;
}

void Windmill::kick() noexcept {
	// A GUST: an impulse of torque, Gust x kGustKick / Mass, seeded 1 +- kGustSpread.
	const double gust = std::clamp(static_cast<double>(target_.gust), 0.0, 1.0);
	++gusts_;
	if (gust <= 0.0) {
		return;
	}
	const double spread = 1.0 + kGustSpread * (2.0 * nextUnit() - 1.0);
	pendingKick_ += gust * kGustKick / massOf(target_.mass) * spread;
}

void Windmill::advance(int n) noexcept {
	// THE ROTOR, n samples further ahead of the sound.
	latchSeed();
	const double dt = 1.0 / sampleRate_;
	const double mass = massOf(target_.mass);
	const double c = dragOf(target_.drag);
	const double topHz = topHzOf(target_.top, target_.track, key_);
	const double g = std::clamp(static_cast<double>(target_.governor), 0.0, 1.0);
	const double spb = secondsPerBeat();
	const double bps = 1.0 / (spb * sampleRate_);
	const int sails = std::clamp(target_.sails, kSailsMin, kSailsMax);
	const double width = sailWidthOf(target_.width);
	const double wind = std::clamp(static_cast<double>(target_.wind), 0.0, 1.0) * windOf(env_);
	const double breeze = std::clamp(static_cast<double>(target_.breeze), 0.0, 1.0);
	const int turbPeriod = std::max(1, static_cast<int>(std::lround(sampleRate_ / kTurbulenceHz)));
	const double turbStep = stepFor(0.5 / kTurbulenceHz, sampleRate_);
	const double tau = governorTauOf(mass);
	const double phaseGain = 1.0 / (4.0 * tau);
	const int rate = std::clamp(target_.rate, 0, static_cast<int>(device::kDivisionCount) - 1);
	for (int i = 0; i < n && pending_ < kRing; ++i) {
		// TURBULENCE: a seeded walk, a new place every 1 / kTurbulenceHz, eased toward.
		if (--turbLeft_ <= 0) {
			turbLeft_ = turbPeriod;
			turbTo_ = 2.0 * nextUnit() - 1.0;
		}
		turb_ += (turbTo_ - turb_) * turbStep;
		const double drive = (wind + breeze) * (1.0 + kTurbulence * turb_);
		drive_ = drive;
		if (target_.brake) {
			s_ -= (kBrake + 2.0 * s_) / mass * dt;
			pendingKick_ = 0.0;
			targetSpeed_ = -1.0;
		}
		else {
			double accel = freeAccelOf(s_, drive, c, mass);
			if (g > 0.0) {
				double div = device::kDivisionBeats[static_cast<size_t>(rate)];
				if (target_.steps) {
					rung_ = rungOf(freeSpeedOf(drive, c) * topHz, rung_, topHz, spb, target_.triplet);
					div = stepBeatsOf(rung_, target_.triplet);
				}
				const double passHz = std::min(1.0 / (div * spb), kMaxPassHz);
				const double err = wrapHalf(beatsHead_ / div - std::floor(beatsHead_ / div) - passFrac_);
				const double want = (passHz + g * g * phaseGain * err) / topHz;
				targetSpeed_ = passHz / topHz;
				accel = (1.0 - g) * accel + g * (want - s_) / tau;
			}
			else {
				targetSpeed_ = -1.0;
			}
			s_ += accel * dt + pendingKick_;
			pendingKick_ = 0.0;
		}
		s_ = std::clamp(s_, 0.0, kMaxSpeed);
		const double passHz = std::min(s_ * topHz, kMaxPassHz);
		passFrac_ += passHz * dt;
		passFrac_ -= std::floor(passFrac_);
		turn_ += passHz * dt / static_cast<double>(sails);
		turn_ -= std::floor(turn_);
		beatsHead_ += bps;
		const double shape = sailShapeOf(passFrac_, width, edgeOf(target_.edge, width, passHz));
		Ahead& a = ring_[static_cast<size_t>((read_ + pending_) & (kRing - 1))];
		a.shape = static_cast<float>(shape);
		a.spin = static_cast<float>(std::sin(kTwoPi * passFrac_));
		a.speed = static_cast<float>(s_);
		a.passFrac = static_cast<float>(passFrac_);
		a.turnFrac = static_cast<float>(turn_);
		a.passHz = static_cast<float>(passHz);
		++pending_;
		++advanced_;
	}
}

void Windmill::tick() noexcept {
	// THE TICK's WINDOW IS THE NEXT kTickWindow SAMPLES THE SOUND WILL READ, computed now if they are not yet.
	if (pending_ < device::kTickWindow) {
		advance(device::kTickWindow - pending_);
	}
	for (int i = 0; i < device::kTickWindow; ++i) {
		const Ahead& a = ring_[static_cast<size_t>((read_ + i) & (kRing - 1))];
		window_[static_cast<size_t>(Out::Chop)][static_cast<size_t>(i)] = 1.0f - a.shape;
		window_[static_cast<size_t>(Out::Spin)][static_cast<size_t>(i)] = a.spin;
		window_[static_cast<size_t>(Out::Speed)][static_cast<size_t>(i)] = std::clamp(a.speed, 0.0f, 1.0f);
	}
	windowed_ = true;
}

float Windmill::output(size_t o) const noexcept {
	if (o >= static_cast<size_t>(Out::kCount)) {
		return 0.0f;
	}
	if (!windowed_) {
		return o == static_cast<size_t>(Out::Chop) ? 1.0f : 0.0f;
	}
	return window_[o][static_cast<size_t>(device::kTickWindow - 1)];
}

bool Windmill::renderWindow(size_t o, float* window) const noexcept {
	if (o >= static_cast<size_t>(Out::kCount) || window == nullptr || !windowed_) {
		return false;
	}
	std::copy(window_[o].begin(), window_[o].end(), window);
	return true;
}

bool Windmill::holdsTail() const noexcept {
	return env_ > 0.0 || knockOn_ || lineQuiet_ < kLineSamples || quiet_ < quietLimit_;
}

float Windmill::readLine(const std::array<float, kLineSamples>& line, double delay) const noexcept {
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

void Windmill::latchSeed() noexcept {
	// THE SEED IS THE PATCH's: every stream starts from it, at a reset and whenever it changes.
	if (seedLatched_ == target_.seed) {
		return;
	}
	seedLatched_ = target_.seed;
	const uint64_t seed = static_cast<uint64_t>(static_cast<uint32_t>(target_.seed));
	rng_ = (seed + 1) * 0x9e3779b97f4a7c15ull;
	noiseRng_ = (seed + 7) * 0xbf58476d1ce4e5b9ull;
	poisson_.seed(seed ^ 0x77696e646d696c6cull);
	turbLeft_ = 0;
}

void Windmill::processFrames(float* left, float* right, int frames, bool mono) noexcept {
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

	const bool filter = static_cast<Shade>(target_.shade) == Shade::Filter;
	const double damping = shadeDampingOf(target_.reso);
	const double circle = std::clamp(static_cast<double>(target_.circle), 0.0, 1.0);
	const double doppler = std::clamp(static_cast<double>(target_.doppler), 0.0, 1.0) * kDopplerSeconds * sampleRate_;
	const double itdMax = kItdSeconds * sampleRate_;
	const double whoosh = std::clamp(static_cast<double>(target_.whoosh), 0.0, 1.0);
	const double creak = std::clamp(static_cast<double>(target_.creak), 0.0, 1.0);
	const double width = sailWidthOf(target_.width);
	const double nyquistHz = 0.45 * sampleRate_;
	const bool hpOn = static_cast<double>(target_.hpWet) > fx::kWetHighpassLog2Min + 1.0e-6;
	hp_.set(fx::highpassAt(hpOn, std::exp2(static_cast<double>(target_.hpWet)), sampleRate_, kHpNyquistFraction));
	subThru_ = target_.subThru && hpOn;
	mix_.set(std::clamp(target_.mix, 0.0f, 1.0f));
	const double knockDecay = std::exp(-1.0 / (kCreakSeconds * sampleRate_));

	for (int f = 0; f < frames; ++f) {
		// THE ROTOR's NEXT SAMPLE — computed by the tick, or here on a host that does not tick it.
		if (pending_ <= 0) {
			advance(device::kTickWindow);
		}
		const Ahead a = ring_[static_cast<size_t>(read_)];
		read_ = (read_ + 1) & (kRing - 1);
		--pending_;
		const double shape = a.shape;
		lastShape_ = shape;
		lastPassHz_ = a.passHz;
		lastTurn_ = a.turnFrac;
		lastSpeed_ = a.speed;

		float xl = left[f];
		float xr = mono ? xl : right[f];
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

		// THE SAILS CUT THE SOUND: a gate, or a resonant lowpass closing with an exact open.
		double wl = xl;
		double wr = xr;
		if (filter) {
			const double hz = std::min(shadeHzOf(shape, target_.cut), nyquistHz);
			const double g = std::tan(std::numbers::pi * hz / sampleRate_);
			const double blend = shadeBlendOf(shape, target_.cut);
			const LowBand lowL = svfStep(shadeSvf_[0].ic1, shadeSvf_[0].ic2, wl, g, damping);
			wl += blend * (lowL.low - wl);
			if (!mono) {
				const LowBand lowR = svfStep(shadeSvf_[1].ic1, shadeSvf_[1].ic2, wr, g, damping);
				wr += blend * (lowR.low - wr);
			}
			else {
				wr = wl;
			}
		}
		else {
			const double gain = gateGainOf(shape, target_.cut);
			wl *= gain;
			wr *= gain;
		}

		// THE MILL's OWN SOUND, at the sound's wind.
		const double s = a.speed;
		const double own = ownLevelOf(env_);
		if (whoosh > 0.0 && own > 0.0 && s > kStillSpeed) {
			const double d = wrapHalf(static_cast<double>(a.passFrac) - (0.5 - 0.5 * width)) / kWhooshWidth;
			const double bump = std::exp(-d * d);
			const double hz = std::min(kWhooshHz * (1.0 + kWhooshRise * std::min(s, 2.0)), nyquistHz);
			const LowBand bp = svfStep(whooshSvf_.ic1, whooshSvf_.ic2, nextNoise(), std::tan(std::numbers::pi * hz / sampleRate_), 0.7);
			const double w = whoosh * kWhooshGain * own * std::min(1.0, 2.0 * s) * bump * bp.band;
			wl += w;
			wr += w;
		}
		else {
			whooshSvf_ = {};
		}
		const double slow = s > kStillSpeed ? std::clamp(1.0 - s / kCreakTop, 0.0, 1.0) : 0.0;
		const int tooth = static_cast<int>(static_cast<double>(a.turnFrac) * kCreakTeeth) % kCreakTeeth;
		if (tooth != lastTooth_) {
			if (lastTooth_ >= 0 && creak > 0.0 && own > 0.0 && slow > 0.0) {
				const double size = creak * kCreakGain * own * slow * (0.5 + nextUnit());
				const double hz = kCreakHz * (0.8 + 0.4 * nextUnit());
				const double w = kTwoPi * hz / sampleRate_;
				knockCr_ = knockDecay * std::cos(w);
				knockCi_ = knockDecay * std::sin(w);
				knockRe_ = 0.0;
				knockIm_ += size;
				knockOn_ = true;
				++clicks_;
			}
			lastTooth_ = tooth;
		}
		if (knockOn_) {
			const double re = knockRe_ * knockCr_ - knockIm_ * knockCi_;
			const double im = knockRe_ * knockCi_ + knockIm_ * knockCr_;
			knockRe_ = re;
			knockIm_ = im;
			wl += im;
			wr += im;
			if (std::fabs(re) + std::fabs(im) < 1.0e-9) {
				knockRe_ = knockIm_ = 0.0;
				knockOn_ = false;
			}
		}
		if (creak > 0.0 && own > 0.0 && slow > 0.0) {
			const LowBand bp = svfStep(groanSvf_.ic1, groanSvf_.ic2, nextNoise(), std::tan(std::numbers::pi * kGroanHz / sampleRate_), 0.12);
			const double w = creak * kGroanGain * own * slow * bp.band;
			wl += w;
			wr += w;
		}
		else {
			groanSvf_ = {};
		}

		// AROUND YOU: the line circles the sound and the tips bend it.
		constexpr int mask = kLineSamples - 1;
		lineAt_ = (lineAt_ + 1) & mask;
		lineL_[static_cast<size_t>(lineAt_)] = static_cast<float>(wl);
		lineR_[static_cast<size_t>(lineAt_)] = static_cast<float>(wr);
		lineQuiet_ = (wl == 0.0 && wr == 0.0) ? std::min(lineQuiet_ + 1, kLineSamples) : 0;
		if (circle > 0.0 || doppler > 0.0) {
			const double angle = kTwoPi * static_cast<double>(a.turnFrac);
			const double side = circle * std::sin(angle);
			const double dop = doppler * 0.5 * (1.0 - std::cos(angle));
			const double itd = itdMax * std::fabs(side);
			wl = readLine(lineL_, dop + (side > 0.0 ? itd : 0.0));
			wr = readLine(lineR_, dop + (side < 0.0 ? itd : 0.0));
			// THE FAR EAR: dipped, and into the head's shadow.
			for (int e = 0; e < 2; ++e) {
				double& y = e == 0 ? wl : wr;
				shadow_[static_cast<size_t>(e)] = snapped(shadow_[static_cast<size_t>(e)] + (y - shadow_[static_cast<size_t>(e)]) * shadowStep_);
				const bool far = e == 0 ? side > 0.0 : side < 0.0;
				if (far) {
					const double u = std::fabs(side);
					y = (1.0 - kFarDip * u) * (y + kShadowShare * u * (shadow_[static_cast<size_t>(e)] - y));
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
			if (!mono) {
				wr = static_cast<double>(hp_.wet(1, static_cast<float>(wr)));
				const fx::WetHighpass::Split spR = hp_.split(1, xr);
				wr += subThru_ ? static_cast<double>(spR.low) : 0.0;
				dryR = m > 0.0f ? static_cast<double>(spR.whole) : dryR;
			}
		}
		const double dryShare = target_.dub ? 1.0 : 1.0 - static_cast<double>(m);
		const float outL = static_cast<float>(dryShare * dryL + static_cast<double>(m) * wl);
		left[f] = outL;
		bool sound = outL != 0.0f;
		if (!mono) {
			const float outR = static_cast<float>(dryShare * dryR + static_cast<double>(m) * wr);
			right[f] = outR;
			sound = sound || outR != 0.0f;
		}
		quiet_ = sound ? 0 : std::min(quiet_ + 1, quietLimit_);
	}
	notes_.end(frames);
	publish();
}

void Windmill::publish() noexcept {
	if (sink_.publish == nullptr) {
		return;
	}
	std::array<float, static_cast<size_t>(Reading::kCount)> v {};
	const Ahead& a = ring_[static_cast<size_t>((read_ - 1) & (kRing - 1))];
	v[static_cast<size_t>(Reading::Turn)] = a.turnFrac;
	v[static_cast<size_t>(Reading::Speed)] = a.speed;
	v[static_cast<size_t>(Reading::Target)] = static_cast<float>(targetSpeed_);
	v[static_cast<size_t>(Reading::Wind)] = static_cast<float>(drive_);
	v[static_cast<size_t>(Reading::Rung)] = target_.steps && target_.governor > 0.0f ? static_cast<float>(rung_) : -1.0f;
	v[static_cast<size_t>(Reading::Sails)] = static_cast<float>(std::clamp(target_.sails, kSailsMin, kSailsMax));
	v[static_cast<size_t>(Reading::Open)] = 1.0f - a.shape;
	v[static_cast<size_t>(Reading::GustSeq)] = static_cast<float>(gusts_ % 65536u);
	v[static_cast<size_t>(Reading::TopHz)] = static_cast<float>(topHzOf(target_.top, target_.track, key_));
	v[static_cast<size_t>(Reading::PassHz)] = a.passHz;
	v[static_cast<size_t>(Reading::SecondsPerBeat)] = static_cast<float>(secondsPerBeat());
	sink_.publish(sink_.context, v.data(), v.size());
}

void Windmill::processStereo(float* left, float* right, int frames) noexcept {
	if (left == right) {
		processMono(left, frames);
		return;
	}
	processFrames(left, right, frames, false);
}

void Windmill::processMono(float* mono, int frames) noexcept {
	// THE MONO ROAD IS THE STEREO ROAD's LEFT, sample for sample: Circle's far ear reaches the left from the right.
	for (int at = 0; at < frames; at += kMonoChunk) {
		const int n = std::min(kMonoChunk, frames - at);
		std::copy(mono + at, mono + at + n, monoRight_.begin());
		processFrames(mono + at, monoRight_.data(), n, false);
	}
}

//--------------------------------------------------------------------------------------------------//
// THE OPS TABLES — what the registry holds.                                                         //
//--------------------------------------------------------------------------------------------------//

namespace {

struct OpsWindmill {
	Windmill engine {};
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

OpsWindmill* asMill(void* storage) noexcept {
	return static_cast<OpsWindmill*>(storage);
}
const OpsWindmill* asMill(const void* storage) noexcept {
	return static_cast<const OpsWindmill*>(storage);
}

bool formatText(size_t control, double value, const device::TextView&, char* out, size_t size) {
	const auto say = [&](const char* text) {
		std::snprintf(out, size, "%s", text);
		return true;
	};
	switch (static_cast<Param>(control)) {
	case Param::HpWet: return value <= fx::kWetHighpassLog2Min + 1.0e-6 ? say("Off") : false;
	default: return false;
	}
}

} // namespace

const device::AudioOps kAudioOps {
	.stateBytes = sizeof(OpsWindmill),
	.stateAlign = alignof(OpsWindmill),
	.construct = [](void* storage) { new (storage) OpsWindmill {}; },
	.destruct = [](void* storage) { asMill(storage)->~OpsWindmill(); },
	.prepare = [](void* storage, double sampleRate, int) { asMill(storage)->engine.prepare(sampleRate); },
	.reset = [](void* storage) { asMill(storage)->engine.reset(); },
	.setFields = [](void* storage, const float* fields, size_t fieldsPresent) {
		asMill(storage)->setFields(fields, fieldsPresent);
	},
	.processStereo = [](void* storage, float* left, float* right, int frames) {
		asMill(storage)->engine.processStereo(left, right, frames);
	},
	.processMono = [](void* storage, float* mono, int frames) { asMill(storage)->engine.processMono(mono, frames); },
	.setNoteContext = [](void* storage, const device::NoteContext& note) { asMill(storage)->engine.setTickPhase(note.tickPhase); },
	.setTransportClock = [](void* storage, const device::TransportClock& clock) {
		asMill(storage)->engine.setTransportClock(clock);
	},
	.setReadingsSink = [](void* storage, device::ReadingsSink sink) { asMill(storage)->engine.setReadingsSink(sink); },
	.holdsTail = [](const void* storage) { return asMill(storage)->engine.holdsTail(); },
};

const device::ModOps kModOps {
	.stateBytes = sizeof(OpsWindmill),
	.stateAlign = alignof(OpsWindmill),
	.construct = [](void* storage) { kAudioOps.construct(storage); },
	.destruct = [](void* storage) { kAudioOps.destruct(storage); },
	.prepare = [](void* storage, double sampleRate) { asMill(storage)->engine.prepare(sampleRate); },
	.reset = [](void* storage) { asMill(storage)->engine.reset(); },
	.setFields = [](void* storage, const float* fields, size_t fieldsPresent) {
		asMill(storage)->setFields(fields, fieldsPresent);
	},
	.blockSamples = static_cast<size_t>(device::kTickWindow),
	.tick = [](void* storage, const device::ModTickContext&) { asMill(storage)->engine.tick(); },
	.outputAt = [](const void* storage, size_t output) { return asMill(storage)->engine.output(output); },
	// NO PLAYHEAD: the picture draws the mill from the readings.
	.playhead = nullptr,
	// THE TICK AS A CURVE: the very samples the sound is cut by (`Windmill::tick`).
	.renderWindow = [](const void* storage, size_t output, bool forNote, int32_t, int16_t, int16_t, bool, float* window) {
		return !forNote && asMill(storage)->engine.renderWindow(output, window);
	},
};

const device::TextOps kTextOps { .format = &formatText };

const device::NoteOps kNoteOps {
	.stateBytes = sizeof(OpsWindmill),
	.stateAlign = alignof(OpsWindmill),
	.construct = [](void* storage) { new (storage) OpsWindmill {}; },
	.destruct = [](void* storage) { asMill(storage)->~OpsWindmill(); },
	.prepare = [](void* storage, double sampleRate) { asMill(storage)->engine.prepare(sampleRate); },
	.setFields = [](void* storage, const float* fields, size_t fieldsPresent) {
		asMill(storage)->setFields(fields, fieldsPresent);
	},
	// **A LISTENER, SO A PASS-THROUGH** (Marble Run's): every note goes on down the chain as it came; with Notes or Track
	// on, its onsets are queued for the next process call.
	.processNotes =
	    [](void* storage, const device::NoteEvent* in, size_t inCount, device::NoteEvent* out, size_t outCapacity,
	       size_t* outCount) {
		    const size_t n = std::min(inCount, outCapacity);
		    std::copy(in, in + n, out);
		    *outCount = n;
		    asMill(storage)->engine.queueNotes(in, n);
	    },
	.listensOnly = true,
	.active = [](const void* storage) {
		const Settings& t = asMill(storage)->engine.target();
		return t.feedNotes || t.track;
	},
};

} // namespace feathers::fx::windmill
