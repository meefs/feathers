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


#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include "fx/pinwheel/pinwheel.h"
#include "fx/pinwheel/pinwheel_types.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// PINWHEEL — every claim is a value: a rotor settling where its law balances, coasting and braking to an exact stop, a
// gust's kick over each rotor's own Mass, Drive motoring a rotor to its Top, a governor's lock onto the grid and the
// Steps ladder's rung (rotor 1's, and a Free rotor's its own), a Geared rotor's passes at Ratio x rotor 1's, the petal
// window by its outline and its Symmetry, each effect against the very curve the tick publishes (Gate, Filter's exact
// open, Pan's equal power, Crush's bits, Repeat's loop), the effects in order and combined by the largest window, Air
// on each leading edge, Doppler's delay, the scope, the feeds, the mono road, and the tail reaching exact silence.

namespace pw = feathers::fx::pinwheel;
using Engine = pw::Pinwheel;
namespace device = feathers::device;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr int kTick = device::kTickWindow;

/// A QUIET BASE: no wind, no breeze, the wet alone; rotor 1 on, routed to Gate (the defaults).
pw::Settings base() {
	pw::Settings s;
	s.wind = 0.0f;
	s.breeze = 0.0f;
	s.mix = 1.0f;
	return s;
}

pw::RotorSettings& rot(pw::Settings& s, int k) {
	return s.rotors[static_cast<size_t>(k)];
}
pw::EffectSettings& eff(pw::Settings& s, pw::Effect e) {
	return s.effects[static_cast<size_t>(e)];
}
/// ONLY effect `e`, driven by rotor 1 alone, at Depth `depth`.
void only(pw::Settings& s, pw::Effect e, float depth) {
	for (pw::EffectSettings& x : s.effects) {
		x.route = {};
	}
	eff(s, e).route[0] = true;
	eff(s, e).depth = depth;
}

std::unique_ptr<Engine> made(const pw::Settings& s) {
	auto e = std::make_unique<Engine>();
	e->setTarget(s);
	e->prepare(kSampleRate);
	return e;
}

/// A HOST's TICK GRID: the tick, then the tick's samples, each block kTick long.
void runTicked(Engine& e, std::vector<float>& l, std::vector<float>& r) {
	for (size_t i = 0; i < l.size(); i += kTick) {
		e.tick();
		const int n = static_cast<int>(std::min<size_t>(kTick, l.size() - i));
		e.processStereo(l.data() + i, r.data() + i, n);
	}
}

void runSilent(Engine& e, double seconds) {
	std::vector<float> l(static_cast<size_t>(seconds * kSampleRate), 0.0f);
	std::vector<float> r = l;
	runTicked(e, l, r);
}

double wrapHalf(double x) {
	return x - std::floor(x + 0.5);
}

/// EACH TICK's WINDOW OF ONE OUTPUT, then the tick's samples of a constant input: what came out, and the window.
struct Ticked {
	std::vector<float> window;
	std::vector<float> left;
	std::vector<float> right;
};
Ticked runWindowed(Engine& e, pw::Out out, int blocks, float inL, float inR) {
	Ticked t;
	std::array<float, kTick> w {};
	for (int b = 0; b < blocks; ++b) {
		e.tick();
		REQUIRE(e.renderWindow(static_cast<size_t>(out), w.data()));
		std::vector<float> l(kTick, inL);
		std::vector<float> r(kTick, inR);
		e.processStereo(l.data(), r.data(), kTick);
		t.window.insert(t.window.end(), w.begin(), w.end());
		t.left.insert(t.left.end(), l.begin(), l.end());
		t.right.insert(t.right.end(), r.begin(), r.end());
	}
	return t;
}

int leadingEdges(const std::vector<float>& w) {
	int n = 0;
	for (size_t i = 1; i < w.size(); ++i) {
		n += (w[i] > 0.0f && w[i - 1] == 0.0f) ? 1 : 0;
	}
	return n;
}

struct Capture {
	std::vector<float> values;
	static void publish(void* context, const float* v, size_t n) {
		auto* c = static_cast<Capture*>(context);
		c->values.assign(v, v + n);
	}
};

/// THE OUTLINE, RESTATED from the concept's formula: round blended by Edge into the ogee lotus (bow + spire), its steep
/// parts floored at `floorU`.
double outlineRestated(double u, double edge, double floorU) {
	const double x = std::clamp(u, 0.0, 1.0);
	const double round = std::pow(std::sin(0.5 * kPi * x), 2.0);
	const double bw = std::min(1.0, std::max(pw::kLotusBowWidth, floorU));
	const double t = 1.0 - std::min(1.0, x / bw);
	const double tau = std::max(pw::kLotusTipRound, floorU);
	const double spire = 1.0 - (std::pow(1.0 - x + tau, pw::kLotusSpire) - std::pow(tau, pw::kLotusSpire))
	                               / (std::pow(1.0 + tau, pw::kLotusSpire) - std::pow(tau, pw::kLotusSpire));
	const double lotus = pw::kLotusBow * (1.0 - t * t * t) + (1.0 - pw::kLotusBow) * spire;
	// ROUND TO LOTUS OVER 0 .. 0.6, LOTUS TO SQUARE OVER 0.6 .. 1; the square rising over max(1e-3, the floor).
	const double knee = static_cast<double>(0.6f);
	const double e = std::clamp(static_cast<double>(static_cast<float>(edge)), 0.0, 1.0);
	if (e <= knee) {
		return round + (e / knee) * (lotus - round);
	}
	const double square = std::min(1.0, x / std::max(1.0e-3, floorU));
	return lotus + ((e - knee) / (1.0 - knee)) * (square - lotus);
}

/// TODAY's OLD LAW, for Edge 0.6 to be checked against: round blended by an old Edge into the lotus.
double oldOutline(double u, double oldEdge, double floorU) {
	const double x = std::clamp(u, 0.0, 1.0);
	const double round = std::sin(0.5 * kPi * x) * std::sin(0.5 * kPi * x);
	const double lotus = pw::kLotusBow * pw::lotusBowOf(x, floorU) + (1.0 - pw::kLotusBow) * pw::lotusSpireOf(x, floorU);
	return round + std::clamp(oldEdge, 0.0, 1.0) * (lotus - round);
}

/// SYMMETRY, RESTATED: each zone's amount from its triangle, the fade over the first half unit.
pw::Symmetry symmetryRestated(int zone, double c) {
	pw::Symmetry s;
	if (std::fabs(c) < pw::kSymDeadZone) {
		return s;
	}
	const double fade = std::min(1.0, std::fabs(c) / pw::kSymFadeIn);
	const auto tri = [](double x) {
		const double f = x - std::floor(x);
		return 1.0 - std::fabs(2.0 * f - 1.0);
	};
	const auto amt = [&](double rate, double off) { return fade * (0.4 + 0.6 * tri(c * rate + off)); };
	const double phi = (1.0 + std::sqrt(5.0)) / 2.0;
	if (zone == 0) s.width = amt(1.0 / std::sqrt(phi), 0.25);
	if (zone == 1) s.edge = amt(1.0 / std::sqrt(phi), 0.25);
	if (zone == 2) s.phase = amt(1.0 / std::sqrt(phi), 0.25);
	// THE LEAN: c itself over the first unit; past it a turn through the opposite sign times a wandering depth.
	const auto lean = [&](double rate) {
		const double a = std::fabs(c);
		const double sign = c < 0.0 ? -1.0 : 1.0;
		if (a <= 1.0) return sign * a;
		return sign * (1.0 - 2.0 * tri(0.5 * (a - 1.0) * rate)) * (0.6 + 0.4 * (1.0 - tri((a - 1.0) * rate * phi)));
	};
	if (zone == 3) s.asym = lean(1.0 / std::sqrt(phi));
	if (zone == 4) {
		s.width = amt(std::sqrt(phi), 0.1);
		s.edge = amt(phi, 0.3);
		s.phase = amt(phi * std::sqrt(phi), 0.7);
		s.asym = lean(phi * phi);
	}
	return s;
}

/// A ROTOR's WINDOW, RESTATED: the largest over its petals of their outlines, each petal at its own centre, width, edge.
double windowRestated(double turn, int petals, double width, double edge, const pw::Symmetry& sym, double passHz) {
	const double phi = (1.0 + std::sqrt(5.0)) / 2.0;
	const auto tri = [](double x) {
		const double f = x - std::floor(x);
		return 1.0 - std::fabs(2.0 * f - 1.0);
	};
	double best = 0.0;
	for (int j = 0; j < petals; ++j) {
		const double centre = (j + 0.5 + pw::kSymPhaseSpan * sym.phase * (tri((j + 1) / std::pow(phi, 4)) - 0.5)) / petals;
		const double w = std::clamp(width * (1.0 + pw::kSymWidthSpan * sym.width * (2.0 * tri((j + 1) / phi) - 1.0)), pw::kWidthMin, 1.0);
		const double e = std::clamp(edge + pw::kSymEdgeSpan * sym.edge * (tri((j + 1) / std::pow(phi, 3)) - 0.5), 0.0, 1.0);
		// THE COMMON LEAN, each petal 1 +- 0.3 x its golden point, the ring's most-leaning petal at 0.95 x |lean|.
		const auto vary = [&](int i) { return 1.0 + 0.3 * (2.0 * tri((i + 1) / std::pow(phi, 5)) - 1.0); };
		double most = 0.0;
		for (int i = 0; i < petals; ++i) most = std::max(most, vary(i));
		const double k = sym.asym == 0.0 ? 0.0 : 0.95 * sym.asym * vary(j) / most;
		const double sd = wrapHalf(turn - centre) * petals;
		const double d = std::fabs(sd);
		if (d >= 0.5 * w) {
			continue;
		}
		// LEANING, RESTATED: the peak at x = k, each side mapped onto 0..1 over its own share, its floor at that share.
		const double x = sd / (0.5 * w);
		const double side = x <= k ? 1.0 + k : 1.0 - k;
		const double u = k == 0.0 ? 1.0 - d / (0.5 * w) : (x <= k ? (x + 1.0) / (k + 1.0) : (1.0 - x) / (1.0 - k));
		const double floorU = pw::kMinEdgeSeconds * passHz / (0.5 * w * (k == 0.0 ? 1.0 : side));
		best = std::max(best, outlineRestated(u, static_cast<float>(e), floorU));
	}
	return best;
}

} // namespace

TEST_CASE("Pinwheel's laws: a rotor balances where freeSpeedOf says, the outline, the ladder, Top, Track, Ratio, Pan, Crush, Repeat") {
	for (const float drag : { 0.0f, 0.5f, 1.0f }) {
		const double c = pw::dragOf(drag);
		CHECK(pw::freeSpeedOf(1.0 + pw::kStatic, c) == doctest::Approx(1.0).epsilon(1e-12));
		CHECK(pw::freeSpeedOf(pw::kDriveWind, c) == doctest::Approx(1.0).epsilon(1e-12)); // Drive settles at Top
		const double s = pw::freeSpeedOf(0.3, c);
		CHECK(s > 0.0);
		CHECK(std::fabs(pw::freeAccelOf(s, 0.3, c, 0.5)) < 1e-12);
		CHECK(pw::freeSpeedOf(0.5 * pw::kStatic, c) == 0.0);
	}
	// THE OUTLINE: 0 at the side, 1 at the centre for every Edge; the round one a sin^2; the lotus an ogee, restated.
	for (const float e : { 0.0f, 0.4f, 1.0f }) {
		CHECK(pw::petalOutlineOf(0.0, e) == 0.0);
		CHECK(pw::petalOutlineOf(1.0, e) == doctest::Approx(1.0).epsilon(1e-12));
		for (const double u : { 0.05, 0.25, 0.5, 0.8, 0.99 }) {
			CHECK(pw::petalOutlineOf(u, e) == doctest::Approx(outlineRestated(u, e, 0.0)).epsilon(1e-12));
		}
	}
	const auto bend = [](double u) {
		const double h = 1.0e-3;
		return pw::petalOutlineOf(u + h, 0.6f) - 2.0 * pw::petalOutlineOf(u, 0.6f) + pw::petalOutlineOf(u - h, 0.6f);
	};
	CHECK(bend(0.1) < 0.0); // the sides bow out low
	CHECK(bend(0.9) > 0.0); // then curve in to the point
	CHECK((1.0 - pw::petalOutlineOf(0.999, 0.6f)) / 0.001 > 1.0);
	CHECK((1.0 - pw::petalOutlineOf(0.999, 0.0f)) / 0.001 < 0.01);
	const double atTip = (1.0 - pw::petalOutlineOf(1.0 - 1.0e-7, 0.6f)) / 1.0e-7;
	CHECK(std::isfinite(atTip));
	CHECK(atTip < 1.0e3);
	CHECK((1.0 - pw::petalOutlineOf(1.0 - 1.0e-7, 0.6f, 0.05)) / 1.0e-7 < atTip); // floored, blunter in the sound
	// THE LADDER AT 120 BPM, in turns, straight rungs only: a turn every 4, 2, 1, 1/2, 1/4, 1/8 beats is 0.5 .. 16 a second.
	CHECK(pw::rungOf(5.0, 0, 64.0, 0.5) == 3);
	CHECK(pw::rungOf(6.0, 3, 64.0, 0.5) == 3);
	CHECK(pw::rungOf(7.0, 3, 64.0, 0.5) == 4);
	CHECK(pw::topRungOf(5.0, 0.5) == 3);
	CHECK(pw::stepBeatsOf(2) == 1.0);
	// TOP: the grid's whole steps, rounded onto them; past 1/32, as set; in Hz over the beat; Track by the note.
	CHECK(pw::topRateOf(0.4f) == 0.0);
	CHECK(pw::topRateOf(2.6f) == 3.0);
	CHECK(pw::topRateOf(4.3f) == doctest::Approx(4.3).epsilon(1e-6));
	CHECK(pw::topHzOf(0.0f, 0.5, false, -1) == doctest::Approx(2.0));
	CHECK(pw::topHzOf(2.0f, 0.5, true, 72) == doctest::Approx(16.0).epsilon(1e-12));
	for (const double r : pw::kRatios) {
		CHECK(r * pw::kThetaCycle == std::round(r * pw::kThetaCycle));
	}
	CHECK(pw::panGainsOf(0.0).left == doctest::Approx(1.0).epsilon(1e-12));
	CHECK(pw::panGainsOf(1.0).right == doctest::Approx(std::sqrt(2.0)).epsilon(1e-12));
	CHECK(pw::crushStepOf(1.0) == doctest::Approx(0.25));
	CHECK(pw::crushHoldOf(1.0) == 16);
	CHECK(pw::crushBitsShareOf(1.0f) == 0.0);
	CHECK(pw::crushRateShareOf(0.0f) == 0.0);
	// THE FILTER's FREQUENCY: Cutoff moved by Depth x shape octaves, either way, clamped to 20 Hz .. below Nyquist.
	CHECK(pw::filterHzOf(500.0, 0.0, kSampleRate) == doctest::Approx(500.0).epsilon(1e-12));
	CHECK(pw::filterHzOf(500.0, 2.0, kSampleRate) == doctest::Approx(2000.0).epsilon(1e-12));
	CHECK(pw::filterHzOf(500.0, -2.0, kSampleRate) == doctest::Approx(125.0).epsilon(1e-12));
	CHECK(pw::filterHzOf(40.0, -6.0, kSampleRate) == 20.0);
	CHECK(pw::filterHzOf(18000.0, 6.0, kSampleRate) == doctest::Approx(0.45 * kSampleRate).epsilon(1e-12));
	CHECK(pw::filterCutoffHzOf(static_cast<float>(pw::kFilterHzLog2Min)) == doctest::Approx(20.0).epsilon(1e-6));
	CHECK(pw::filterCutoffHzOf(static_cast<float>(pw::kFilterHzLog2Max)) == doctest::Approx(18000.0).epsilon(1e-6));
	CHECK(pw::repeatSliceOf(1, 0.5, kSampleRate) == 3000);
	CHECK(pw::repeatSliceOf(4, 0.5, kSampleRate) == pw::kRepeatLine / 4);
	// THE ROTORS' PARAMS: rotor 1 has no Rotor or Ratio; 2 and 3 do.
	CHECK(pw::rotorParamIndex(0, pw::RField::Clutch) == pw::kNoParam);
	CHECK(pw::rotorParamIndex(0, pw::RField::Ratio) == pw::kNoParam);
	CHECK(pw::rotorParam(0, pw::RField::Mass) == pw::Param::R1Mass);
	CHECK(pw::rotorParam(1, pw::RField::Clutch) == pw::Param::R2Clutch);
	CHECK(pw::rotorParam(2, pw::RField::SymTwist) == pw::Param::R3SymTwist);
	CHECK(pw::effectRoute(pw::Effect::Pan, 2) == pw::Param::PanR3);
}

TEST_CASE("Pinwheel's rotor 1 follows its law: a light rotor in a breeze turns at the speed the law balances at") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	rot(s, 0).mass = -4.0f;
	auto e = made(s);
	runSilent(*e, 2.0);
	const double c = pw::dragOf(rot(s, 0).drag);
	double worst = 0.0;
	for (int k = 0; k < 200; ++k) {
		runSilent(*e, 0.01);
		worst = std::max(worst, std::fabs(e->rotorForTest(0).s - pw::freeSpeedOf(e->driveForTest(), c)));
	}
	CHECK(worst < 0.03);
	CHECK(e->rotorForTest(0).s > 0.7);
}

TEST_CASE("Pinwheel coasts to an exact stop when the wind drops, within the friction's bound") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	rot(s, 0).mass = -4.0f;
	auto e = made(s);
	runSilent(*e, 1.0);
	REQUIRE(e->rotorForTest(0).s > 0.7);
	s.breeze = 0.0f;
	e->setTarget(s);
	runSilent(*e, 0.01);
	CHECK(e->rotorForTest(0).s > 0.0);
	const double c = pw::dragOf(rot(s, 0).drag);
	const double bound = pw::massOf(rot(s, 0).mass) / c * std::log(1.0 + c * pw::kMaxSpeed / pw::kStatic);
	runSilent(*e, bound);
	CHECK(e->rotorForTest(0).s == 0.0);
}

TEST_CASE("Pinwheel's gust kicks every rotor by Gust x kGustKick over its own Mass: a quarter as heavy, four times the kick") {
	pw::Settings s = base();
	s.gust = 1.0f;
	rot(s, 0).mass = 1.0f; // 2 s
	rot(s, 1).on = true;
	rot(s, 1).clutch = 0.0f;
	rot(s, 1).mass = -1.0f; // 0.5 s: a quarter
	auto e = made(s);
	runSilent(*e, 0.1);
	REQUIRE(e->rotorForTest(0).s == 0.0);
	s.trig = 1.0f;
	e->setTarget(s);
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	e->tick();
	e->processStereo(l.data(), r.data(), kTick);
	CHECK(e->gustsForTest() == 1);
	e->tick();
	const double heavy = e->rotorForTest(0).s;
	const double light = e->rotorForTest(1).s;
	CHECK(heavy > pw::kGustKick / 2.0 * (1.0 - pw::kGustSpread) * 0.99);
	CHECK(heavy < pw::kGustKick / 2.0 * (1.0 + pw::kGustSpread));
	CHECK(light == doctest::Approx(4.0 * heavy).epsilon(3e-3));
}

TEST_CASE("Pinwheel's Brake stops a rotor from Top in Brake Time at the default Mass, x sqrt(M / M0) heavier, and beats Drive at any strength") {
	const double m0 = std::exp2(pw::kMassLog2Default);
	for (const double seconds : { 0.05, 1.0, 4.0 }) {
		CAPTURE(seconds);
		pw::Settings s = base(); // no wind
		rot(s, 0).drive = true;  // motored to its Top, and still braked
		rot(s, 2).on = true;
		rot(s, 2).clutch = 0.0f;
		rot(s, 2).drive = true;
		rot(s, 2).mass = static_cast<float>(pw::kMassLog2Default + 2.0); // four times as heavy: twice the stop
		s.brakeTime = static_cast<float>(std::log2(seconds));
		auto e = made(s);
		std::vector<float> l(1, 0.0f);
		std::vector<float> r = l;
		for (int n = 0; n < static_cast<int>(12.0 * kSampleRate); ++n) {
			e->processStereo(l.data(), r.data(), 1);
		}
		const double s1 = e->rotorForTest(0).s;
		const double s3 = e->rotorForTest(2).s;
		REQUIRE(s1 == doctest::Approx(1.0).epsilon(0.01));
		REQUIRE(s3 == doctest::Approx(1.0).epsilon(0.02));
		s.brake = true;
		e->setTarget(s);
		// RESTATED, IN THE ROTORS' OWN TIME (they run up to a tick ahead of the sound): a constant deceleration
		// sqrt(M0 / M) / T, so k samples after the Brake, s = s0 - k decel / fs, until it is 0 — from Top, T x sqrt(M / M0).
		const uint64_t a0 = e->advancedForTest();
		const double stored = std::exp2(static_cast<double>(s.brakeTime)); // the control holds log2 s as a float
		const double d1 = std::sqrt(m0 / m0) / stored / kSampleRate;
		const double d3 = std::sqrt(m0 / (4.0 * m0)) / stored / kSampleRate;
		double worst = 0.0;
		long stop1 = -1;
		long stop3 = -1;
		const long horizon = static_cast<long>(2.5 * seconds * kSampleRate) + 256;
		for (long n = 0; n < horizon; ++n) {
			e->processStereo(l.data(), r.data(), 1);
			const auto k = static_cast<double>(e->advancedForTest() - a0);
			worst = std::max(worst, std::fabs(e->rotorForTest(0).s - std::max(0.0, s1 - k * d1)));
			worst = std::max(worst, std::fabs(e->rotorForTest(2).s - std::max(0.0, s3 - k * d3)));
			if (stop1 < 0 && e->rotorForTest(0).s == 0.0) stop1 = static_cast<long>(k);
			if (stop3 < 0 && e->rotorForTest(2).s == 0.0) stop3 = static_cast<long>(k);
		}
		CHECK(worst < 1e-9);
		REQUIRE(stop1 > 0);
		REQUIRE(stop3 > 0);
		// STOPPED WHERE THE LAW SAYS, within the tick the rotors advance in.
		CHECK(std::fabs(static_cast<double>(stop1) - s1 * stored * kSampleRate) <= kTick + 1);
		CHECK(std::fabs(static_cast<double>(stop3) - s3 * stored * 2.0 * kSampleRate) <= kTick + 1);
		// THE STATED TIME: from Top at the default Mass, Brake Time itself.
		CHECK(pw::brakeStopSecondsOf(1.0, m0, seconds) == doctest::Approx(seconds).epsilon(1e-12));
		CHECK(pw::brakeStopSecondsOf(1.0, 4.0 * m0, seconds) == doctest::Approx(2.0 * seconds).epsilon(1e-12));
		// HELD: Drive still on, the rotors stay stopped while the Brake is.
		runSilent(*e, 0.5);
		CHECK(e->rotorForTest(0).s == 0.0);
		CHECK(e->rotorForTest(2).s == 0.0);
	}
	// THE READOUT: ms under a second, s from it.
	char out[32] = {};
	device::TextView view {};
	const auto time = static_cast<size_t>(pw::Param::BrakeTime);
	REQUIRE(pw::kTextOps.format(time, pw::kBrakeLog2Min, view, out, sizeof out));
	CHECK(std::string(out) == "10 ms");
	REQUIRE(pw::kTextOps.format(time, -3.0, view, out, sizeof out));
	CHECK(std::string(out) == "125 ms");
	REQUIRE(pw::kTextOps.format(time, 2.0, view, out, sizeof out));
	CHECK(std::string(out) == "4.00 s");
}

TEST_CASE("Pinwheel's Drive motors a rotor to its Top with no wind; Brake still wins; under Steps it holds Top's rung on the grid") {
	pw::Settings s = base(); // no wind, no breeze
	rot(s, 0).mass = -3.0f;
	rot(s, 0).drive = true;
	auto e = made(s);
	runSilent(*e, 3.0);
	CHECK(e->rotorForTest(0).s == doctest::Approx(1.0).epsilon(0.01)); // its Top
	CHECK(e->rotorForTest(0).turnHz == doctest::Approx(2.0).epsilon(0.01)); // 1/4 at 120 BPM
	// BRAKE WINS.
	s.brake = true;
	e->setTarget(s);
	runSilent(*e, 1.0);
	CHECK(e->rotorForTest(0).s == 0.0);
	// RELEASED, IT COASTS BACK to what the wind holds: none.
	s.brake = false;
	rot(s, 0).drive = false;
	e->setTarget(s);
	runSilent(*e, 0.02);
	CHECK(e->rotorForTest(0).s == 0.0);
	// UNDER STEPS: Top's own rung (1/16 at 64 Hz Top? no: Top 1/16 is 8 turns a second), phase-locked.
	pw::Settings t = base();
	rot(t, 0).mass = -3.0f;
	rot(t, 0).drive = true;
	rot(t, 0).governor = 1.0f;
	rot(t, 0).steps = true;
	rot(t, 0).topRate = 2.0f; // 1/16: 8 turns a second
	auto g = made(t);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	clock.playing = true;
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	double worst = 0.0;
	for (int block = 0; block < 4000; ++block) {
		clock.songPositionBeats = block * kTick / (0.5 * kSampleRate);
		g->setTransportClock(clock);
		g->tick();
		g->processStereo(l.data(), r.data(), kTick);
		if (block > 3000) {
			const double beats = g->beatsHeadForTest() / 0.25;
			worst = std::max(worst, std::fabs(wrapHalf((beats - std::floor(beats)) - (g->rotorForTest(0).theta - std::floor(g->rotorForTest(0).theta)))));
		}
	}
	CHECK(g->rotorForTest(0).rung == 4); // a turn every 1/16
	CHECK(g->rotorForTest(0).turnHz == doctest::Approx(8.0).epsilon(0.01));
	CHECK(worst < 0.01);
}

TEST_CASE("Pinwheel's Gate acts by the very curve its tick publishes: every sample is x (1 - Depth x Overall x Rotor 1)") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	s.depth = 0.5f; // the overall Depth halves it
	only(s, pw::Effect::Gate, 0.8f);
	rot(s, 0).edge = 0.6f;
	auto e = made(s);
	const Ticked t = runWindowed(*e, pw::Out::Rotor1, 400, 0.5f, 0.5f);
	double worst = 0.0;
	for (size_t i = 0; i < t.window.size(); ++i) {
		const double want = 0.5 * (1.0 - 0.8 * 0.5 * static_cast<double>(t.window[i]));
		worst = std::max({ worst, std::fabs(t.left[i] - want), std::fabs(t.right[i] - want) });
	}
	CHECK(worst < 1e-6);
	CHECK(*std::max_element(t.window.begin(), t.window.end()) > 0.999f);
	CHECK(*std::min_element(t.window.begin(), t.window.end()) == 0.0f);
}

TEST_CASE("Pinwheel combines routed rotors by the largest window: Gate on rotors 1 and 2 acts by max(window 1, window 2)") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	only(s, pw::Effect::Gate, 1.0f);
	eff(s, pw::Effect::Gate).route[1] = true;
	rot(s, 1).on = true;
	rot(s, 1).ratio = 1; // 1/3: the two windows apart
	rot(s, 1).petals = 2;
	auto e = made(s);
	double worst = 0.0;
	int apart = 0;
	for (int n = 0; n < 48000; ++n) {
		float l = 0.5f;
		float r = 0.5f;
		if (n % kTick == 0) {
			e->tick();
		}
		e->processStereo(&l, &r, 1);
		const double w1 = e->lastShapeForTest(0);
		const double w2 = e->lastShapeForTest(1);
		const double drive = std::max(w1, w2);
		worst = std::max({ worst, std::fabs(e->lastDriveForTest(pw::Effect::Gate) - drive), std::fabs(l - 0.5 * (1.0 - drive)) });
		apart += std::fabs(w1 - w2) > 0.2 ? 1 : 0;
	}
	CHECK(worst < 1e-6);
	CHECK(apart > 1000);
}

TEST_CASE("Pinwheel's effects run in order: Repeat first catches the clean sound, before Crush") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	only(s, pw::Effect::Repeat, 1.0f);
	eff(s, pw::Effect::Crush).route[0] = true;
	eff(s, pw::Effect::Crush).depth = 1.0f;
	rot(s, 0).edge = 1.0f;
	rot(s, 0).width = 0.9f;
	rot(s, 0).petals = 1;
	rot(s, 0).topRate = 1.0f;
	auto e = made(s);
	int first = 0;
	int clean = 0;
	int tSince = -1;
	int startWas = -1;
	float prev = 0.0f;
	for (int n = 0; n < 3 * 48000; ++n) {
		const float in = static_cast<float>(0.7 * std::sin(2.0 * kPi * 200.0 * n / kSampleRate));
		float l = in;
		float r = in;
		if (n % kTick == 0) {
			e->tick();
		}
		e->processStereo(&l, &r, 1);
		const double shape = e->lastShapeForTest(0);
		const int startNow = e->repeatForTest().startForTest();
		tSince = shape > 0.0 ? ((prev == 0.0f || startNow != startWas) ? 0 : tSince + 1) : -1;
		startWas = startNow;
		prev = static_cast<float>(shape);
		if (tSince >= 0 && tSince < e->repeatForTest().sliceForTest()) {
			++first;
			clean += e->repeatForTest().lastRollForTest() == static_cast<double>(in) ? 1 : 0; // the raw input, not crushed
		}
	}
	CHECK(first > 1000);
	CHECK(clean == first);
}

TEST_CASE("Pinwheel's effect with no rotor routed, or none of its rotors on, or at Depth 0, is skipped: no work, the sound itself") {
	for (int variant = 0; variant < 3; ++variant) {
		CAPTURE(variant);
		pw::Settings s = base();
		s.breeze = 0.5f;
		only(s, pw::Effect::Filter, 1.0f);
		if (variant == 0) {
			eff(s, pw::Effect::Filter).route = {};
		}
		if (variant == 1) {
			rot(s, 0).on = false;
		}
		if (variant == 2) {
			eff(s, pw::Effect::Filter).depth = 0.0f;
		}
		auto e = made(s);
		std::vector<float> in(48000);
		for (size_t i = 0; i < in.size(); ++i) {
			in[i] = static_cast<float>(0.4 * std::sin(2.0 * kPi * 3000.0 * static_cast<double>(i) / kSampleRate));
		}
		std::vector<float> l = in;
		std::vector<float> r = in;
		runTicked(*e, l, r);
		CHECK(l == in);
		for (int x = 0; x < pw::kEffects; ++x) {
			CHECK(e->effectRunsForTest(static_cast<pw::Effect>(x)) == 0u);
		}
	}
}

TEST_CASE("Pinwheel's Spin and Speed outputs are rotor 1's own: sin(2 pi turn) and its speed over Top, to 1") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	s.gust = 1.0f;
	s.feedHits = true;
	rot(s, 0).mass = -3.0f;
	auto e = made(s);
	std::array<float, kTick> spin {};
	std::array<float, kTick> speed {};
	bool over = false;
	for (int block = 0; block < 600; ++block) {
		std::vector<float> l(kTick, block % 50 == 0 ? 0.9f : 0.0f);
		std::vector<float> r = l;
		e->tick();
		REQUIRE(e->pendingForTest() == kTick);
		REQUIRE(e->renderWindow(static_cast<size_t>(pw::Out::Spin), spin.data()));
		REQUIRE(e->renderWindow(static_cast<size_t>(pw::Out::Speed), speed.data()));
		const double theta = e->rotorForTest(0).theta;
		CHECK(spin[kTick - 1] == doctest::Approx(std::sin(2.0 * kPi * (theta - std::floor(theta)))).epsilon(1e-5));
		CHECK(speed[kTick - 1] == doctest::Approx(std::min(1.0, e->rotorForTest(0).s)).epsilon(1e-6));
		over = over || e->rotorForTest(0).s > 1.0;
		e->processStereo(l.data(), r.data(), kTick);
	}
	CHECK(over);
}

TEST_CASE("Pinwheel's governor at its top locks every turn onto the grid's lines: a turn a beat at Rate 1/4") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	rot(s, 0).governor = 1.0f;
	s.rate = 12; // 1/4
	auto e = made(s);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	clock.playing = true;
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	double worst = 0.0;
	for (int block = 0; block < 6000; ++block) {
		clock.songPositionBeats = 17.25 + block * kTick / (0.5 * kSampleRate);
		e->setTransportClock(clock);
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
		if (block > 4500) {
			const double beats = e->beatsHeadForTest();
			const double theta = e->rotorForTest(0).theta;
			worst = std::max(worst, std::fabs(wrapHalf((beats - std::floor(beats)) - (theta - std::floor(theta)))));
		}
	}
	CHECK(e->rotorForTest(0).turnHz == doctest::Approx(2.0).epsilon(0.01));
	CHECK(worst < 0.01);
}

TEST_CASE("Pinwheel's governor with the transport stopped keeps its own count: still a turn a beat") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	rot(s, 0).governor = 1.0f;
	s.rate = 12;
	auto e = made(s);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	clock.playing = false;
	clock.songPositionBeats = 33.0;
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	for (int block = 0; block < 6000; ++block) {
		e->setTransportClock(clock);
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
	}
	CHECK(e->rotorForTest(0).turnHz == doctest::Approx(2.0).epsilon(0.01));
	CHECK(e->beatsHeadForTest() == doctest::Approx(6000.0 * kTick / (0.5 * kSampleRate)).epsilon(1e-9));
}

TEST_CASE("Pinwheel's Steps: rotor 1 holds its rung, and a Free rotor with four times the Top takes its own") {
	pw::Settings s = base();
	s.breeze = 0.1f;
	for (int k : { 0, 1 }) {
		rot(s, k).governor = 1.0f;
		rot(s, k).steps = true;
		rot(s, k).drag = 1.0f;
		rot(s, k).mass = -3.0f;
	}
	rot(s, 0).topRate = 5.0f; // 64 turns a second at 120 BPM
	rot(s, 1).on = true;
	rot(s, 1).clutch = 0.0f;
	rot(s, 1).topRate = 7.0f; // 256
	auto e = made(s);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	e->setTransportClock(clock);
	runSilent(*e, 3.0);
	CHECK(e->rotorForTest(0).rung == 3);
	CHECK(e->rotorForTest(0).turnHz == doctest::Approx(4.0).epsilon(0.02));
	CHECK(e->rotorForTest(1).rung == 5);
	CHECK(e->rotorForTest(1).turnHz == doctest::Approx(16.0).epsilon(0.02));
}

TEST_CASE("Pinwheel's Geared rotors pass at Petals x Ratio x rotor 1's turns: 1, then 2 x 3 at Ratio 2, and 1/3") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	rot(s, 0).topRate = 3.0f;
	rot(s, 0).petals = 1;
	rot(s, 1).on = true;
	rot(s, 1).petals = 3;
	rot(s, 1).ratio = 4; // 2
	rot(s, 2).on = true;
	rot(s, 2).petals = 1;
	rot(s, 2).ratio = 1; // 1/3
	auto a = made(s);
	auto b = made(s);
	auto c = made(s);
	const Ticked one = runWindowed(*a, pw::Out::Rotor1, 3000, 0.0f, 0.0f);
	const Ticked two = runWindowed(*b, pw::Out::Rotor2, 3000, 0.0f, 0.0f);
	const Ticked three = runWindowed(*c, pw::Out::Rotor3, 3000, 0.0f, 0.0f);
	const int n1 = leadingEdges(one.window);
	REQUIRE(n1 > 15);
	CHECK(std::abs(leadingEdges(two.window) - 6 * n1) <= 6);
	CHECK(std::abs(3 * leadingEdges(three.window) - n1) <= 3);
}

TEST_CASE("Pinwheel's Free rotor has its own law: four times the Top settles four times as fast; Geared, it follows rotor 1") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	rot(s, 0).mass = -4.0f;
	rot(s, 0).topRate = 2.0f;
	rot(s, 1).on = true;
	rot(s, 1).clutch = 0.0f;
	rot(s, 1).mass = -4.0f;
	rot(s, 1).topRate = 4.0f;
	auto e = made(s);
	runSilent(*e, 2.0);
	const double hz = e->rotorForTest(0).turnHz;
	CHECK(hz > 0.7 * 8.0);
	CHECK(e->rotorForTest(1).turnHz == doctest::Approx(4.0 * hz).epsilon(0.1));
	rot(s, 1).clutch = 1.0f;
	rot(s, 1).ratio = 4; // 2
	auto g = made(s);
	runSilent(*g, 2.0);
	CHECK(g->rotorForTest(1).turnHz == doctest::Approx(2.0 * g->rotorForTest(0).turnHz).epsilon(1e-9));
}

TEST_CASE("Pinwheel's Clutch at 1 is the rigid lock, to the bit; at 0 the free rotor, to the bit") {
	pw::Settings s = base();
	s.breeze = 0.7f;
	s.gust = 1.0f;
	s.feedHits = true;
	rot(s, 0).mass = -2.0f;
	rot(s, 1).on = true;
	rot(s, 1).ratio = 4; // 2
	rot(s, 1).clutch = 1.0f;
	rot(s, 2).on = true;
	rot(s, 2).clutch = 0.0f;
	// ROTOR 3 FREE ON EXACTLY ROTOR 1's OWN LAW: it must turn as rotor 1 does, sample for sample.
	rot(s, 2).mass = rot(s, 0).mass;
	rot(s, 2).drag = rot(s, 0).drag;
	rot(s, 2).topRate = rot(s, 0).topRate;
	auto e = made(s);
	double worstLock = 0.0;
	double worstFree = 0.0;
	for (int block = 0; block < 2000; ++block) {
		std::vector<float> l(kTick, block % 40 == 0 ? 0.8f : 0.0f);
		std::vector<float> r = l;
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
		double lock = 2.0 * e->rotorForTest(0).theta;
		lock -= pw::kThetaCycle * std::floor(lock / pw::kThetaCycle);
		worstLock = std::max(worstLock, std::fabs(e->rotorForTest(1).theta - lock));
		worstFree = std::max(worstFree, std::fabs(e->rotorForTest(2).s - e->rotorForTest(0).s));
	}
	CHECK(worstLock == 0.0);
	CHECK(worstFree == 0.0);
	CHECK(e->rotorForTest(0).s > 0.1);
}

TEST_CASE("Pinwheel's Clutch at a half: rotor 1's speed reaches rotor 2 by the law's own ODE, slipping") {
	pw::Settings s = base();
	rot(s, 0).mass = -4.0f;
	rot(s, 0).drive = true; // rotor 1 at its Top, steady
	rot(s, 1).on = true;
	rot(s, 1).clutch = 0.0f;
	rot(s, 1).mass = -1.0f; // 0.5 s
	rot(s, 1).topRate = 1.0f; // its own Top: 4 turns a second
	auto e = made(s);
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	for (int b = 0; b < 3000; ++b) {
		e->processStereo(l.data(), r.data(), kTick); // no tick: each call advances exactly its own 64
	}
	REQUIRE(e->rotorForTest(0).s == doctest::Approx(1.0).epsilon(1e-3));
	REQUIRE(e->rotorForTest(1).s == 0.0);
	const double omega1 = e->rotorForTest(0).turnHz;
	s.rotors[1].clutch = 0.5f;
	e->setTarget(s);
	// RESTATED: ds/dt = (1 - c) own + c (target - s) / (kClutchTau M), own the free law with no wind, the target rotor
	// 1's rate over its own Top; no phase term at a half.
	const double c = 0.5;
	const double mass = 0.5;
	const double top2 = 4.0;
	const double target = omega1 / top2;
	double sr = 0.0;
	const double dt = 1.0 / kSampleRate;
	double worst = 0.0;
	for (int b = 0; b < 400; ++b) {
		e->processStereo(l.data(), r.data(), kTick);
		for (int i = 0; i < kTick; ++i) {
			const double own = pw::freeAccelOf(sr, 0.0, pw::dragOf(0.5f), mass) * dt;
			sr = std::clamp(sr + (1.0 - c) * own + c * (target - sr) / (pw::kClutchTau * mass) * dt, 0.0, pw::kMaxSpeed);
		}
		worst = std::max(worst, std::fabs(e->rotorForTest(1).s - sr));
	}
	CHECK(worst < 1e-6);
	// IT SLIPS: settled short of the lock, between its own rest and rotor 1's rate.
	CHECK(sr > 0.3 * target);
	CHECK(sr < 0.99 * target);
}

TEST_CASE("Pinwheel's partial Clutch does not phase-lock: it drifts around the beat, where a full one holds it") {
	pw::Settings s = base();
	s.breeze = 0.6f;
	rot(s, 0).mass = -3.0f;
	rot(s, 1).on = true;
	rot(s, 1).clutch = 0.6f;
	rot(s, 1).mass = -1.0f;
	rot(s, 1).topRate = 1.0f; // its own law wants twice rotor 1's rate: the clutch slips between them
	auto e = made(s);
	runSilent(*e, 2.0);
	double lo = 1.0;
	double hi = -1.0;
	for (int k = 0; k < 400; ++k) {
		runSilent(*e, 0.01);
		const double err = wrapHalf(e->rotorForTest(0).theta - e->rotorForTest(1).theta);
		lo = std::min(lo, err);
		hi = std::max(hi, err);
	}
	CHECK(hi - lo > 0.5); // the phase runs all the way round
	CHECK(pw::clutchPhaseWeightOf(0.6) == 0.0);
	CHECK(pw::clutchPhaseWeightOf(1.0) == 1.0);
}

TEST_CASE("Pinwheel's Edge runs round to lotus to square: 0.6 is the old lotus to the bit, 1 a flat-topped gate with vertical sides, monotone between") {
	// EDGE 0.6 IS TODAY's OLD EDGE 1, exactly, with and without a floor.
	for (const double floorU : { 0.0, 0.01, 0.05 }) {
		for (int i = 0; i <= 200; ++i) {
			const double u = i / 200.0;
			CHECK(pw::petalOutlineOf(u, 0.6f, floorU) == oldOutline(u, 1.0, floorU));
		}
	}
	// AND EDGE 0.3 IS THE OLD 0.5: the first half is the old law, rescaled.
	for (int i = 0; i <= 50; ++i) {
		const double u = i / 50.0;
		CHECK(pw::petalOutlineOf(u, 0.3f) == doctest::Approx(oldOutline(u, static_cast<double>(0.3f) / static_cast<double>(0.6f), 0.0)).epsilon(1e-12));
	}
	// EDGE 1: FLAT ACROSS THE TOP, the sides rising within max(kSquareRise, the floor) — only the floor slows them.
	for (const double floorU : { 0.0, 0.02 }) {
		CAPTURE(floorU);
		const double rise = std::max(pw::kSquareRise, floorU);
		for (int i = 0; i <= 100; ++i) {
			const double u = rise + (1.0 - rise) * i / 100.0;
			CHECK(pw::petalOutlineOf(u, 1.0f, floorU) == 1.0); // flat
		}
		CHECK(pw::petalOutlineOf(0.0, 1.0f, floorU) == 0.0);
		CHECK(pw::petalOutlineOf(0.5 * rise, 1.0f, floorU) == doctest::Approx(0.5).epsilon(1e-12)); // straight up the side
	}
	// MONOTONE IN EDGE WITHIN EACH HALF, at every u: no overshoot. Round to lotus moves each point one way (out at the
	// shoulders, in toward the lotus's point, which lies inside the round petal near its tip); lotus to square moves every
	// point out (the square contains the lotus), the point flattening into the top.
	for (int i = 1; i < 100; ++i) {
		const double u = i / 100.0;
		CAPTURE(u);
		const auto oneWay = [&](int from, int to) {
			const double first = pw::petalOutlineOf(u, static_cast<float>(from) / 100.0f);
			const double last = pw::petalOutlineOf(u, static_cast<float>(to) / 100.0f);
			const double sign = last >= first ? 1.0 : -1.0;
			double was = first;
			bool ok = true;
			for (int k = from + 1; k <= to; ++k) {
				const double now = pw::petalOutlineOf(u, static_cast<float>(k) / 100.0f);
				ok = ok && sign * (now - was) >= -1.0e-12;
				was = now;
			}
			return std::pair<bool, double> { ok, sign };
		};
		CHECK(oneWay(0, 60).first);
		const auto [squareOk, squareSign] = oneWay(60, 100);
		CHECK(squareOk);
		CHECK(squareSign > 0.0); // the square only ever widens the lotus
	}
	// THE RESTATEMENT AT EVERY EDGE (the window's tests use it), and the window of one square petal is the outline.
	for (const float e : { 0.0f, 0.2f, 0.6f, 0.75f, 1.0f }) {
		for (const double u : { 0.0005, 0.05, 0.3, 0.7, 0.999 }) {
			CHECK(pw::petalOutlineOf(u, e, 0.01) == doctest::Approx(outlineRestated(u, e, 0.01)).epsilon(1e-12));
		}
	}
	std::array<pw::Petal, pw::kPetalsMax> sq {};
	sq[0] = pw::Petal { 0.5, 0.6, 1.0f, 0.0 };
	int flat = 0, covered = 0;
	for (int i = 0; i < 100000; ++i) {
		const double w = pw::ringWindowOf(i / 100000.0, 1, sq, 1.0);
		covered += w > 0.0 ? 1 : 0;
		flat += w == 1.0 ? 1 : 0;
	}
	CHECK(static_cast<double>(flat) / covered > 0.95); // a gate: nearly all of the petal at the top
}

TEST_CASE("Pinwheel's Asym leans a petal: its peak moves to x = k, its sides take (1 + k) and (1 - k) of it, its width unchanged; at 0 symmetric, exactly") {
	// THE MAP, restated: [-1, k] onto 0..1, [k, 1] onto 1..0.
	for (const double k : { -0.6, -0.2, 0.3, 0.7 }) {
		CAPTURE(k);
		CHECK(pw::skewedAcrossOf(k, k) == 1.0);           // the peak
		CHECK(pw::skewedAcrossOf(-1.0, k) == 0.0);        // the leading corner
		CHECK(pw::skewedAcrossOf(1.0, k) == 0.0);         // the trailing corner
		CHECK(pw::skewedAcrossOf(k - 0.5 * (1.0 + k), k) == doctest::Approx(0.5).epsilon(1e-12)); // halfway up its side
		CHECK(pw::skewedAcrossOf(k + 0.5 * (1.0 - k), k) == doctest::Approx(0.5).epsilon(1e-12)); // halfway down
		for (const double x : { -0.9, -0.4, 0.1, 0.5, 0.95 }) {
			const double want = x <= k ? (x + 1.0) / (k + 1.0) : (1.0 - x) / (1.0 - k);
			CHECK(pw::skewedAcrossOf(x, k) == doctest::Approx(want).epsilon(1e-12));
		}
	}
	for (const double x : { -1.0, -0.37, 0.0, 0.5, 1.0 }) {
		CHECK(pw::skewedAcrossOf(x, 0.0) == 1.0 - std::fabs(x)); // exact at 0
	}
	// THE WINDOW OF ONE LEANING PETAL: its peak where x = k, its rise and fall in the ratio (1 + k) : (1 - k), its width
	// as before; a pluck (k < 0) rises fast and falls slowly.
	for (const double k : { -0.6, 0.5 }) {
		CAPTURE(k);
		std::array<pw::Petal, pw::kPetalsMax> ps {};
		ps[0] = pw::Petal { 0.5, 0.6, 0.0f, k };
		const int steps = 200000;
		int rise = 0, fall = 0, covered = 0;
		double peakAt = 0.0, peak = -1.0;
		for (int i = 0; i < steps; ++i) {
			const double turn = static_cast<double>(i) / steps;
			const double w = pw::ringWindowOf(turn, 1, ps, 1.0);
			if (w > 0.0) {
				++covered;
				if (turn < 0.5 + k * 0.3) {
					++rise;
				}
				else {
					++fall;
				}
			}
			if (w > peak) {
				peak = w;
				peakAt = turn;
			}
		}
		CHECK(peakAt == doctest::Approx(0.5 + k * 0.3).epsilon(1e-4)); // the centre + k x half-width
		CHECK(static_cast<double>(covered) / steps == doctest::Approx(0.6).epsilon(1e-3)); // the width unchanged
		CHECK(static_cast<double>(rise) / static_cast<double>(fall) == doctest::Approx((1.0 + k) / (1.0 - k)).epsilon(5e-3));
	}
	// THE SAME PETAL AT k = 0: the symmetric window, to the bit.
	std::array<pw::Petal, pw::kPetalsMax> a {}, b {};
	a[0] = pw::Petal { 0.5, 0.6, 0.4f, 0.0 };
	b[0] = a[0];
	for (int i = 0; i < 1000; ++i) {
		const double turn = i / 1000.0;
		const double u = pw::acrossOf(turn + 0.0, 0.6);
		const double want = u < 0.0 ? 0.0 : pw::petalOutlineOf(u, 0.4f, pw::sideFloorOf(0.6, 1.0));
		CHECK(pw::ringWindowOf(turn, 1, a, 1.0) == want);
	}
}

TEST_CASE("Pinwheel's Asym leans every petal one common way, strongly: each within 30% of the ring's lean, the most at 0.95, none at 0; 0 exact") {
	const int asym = static_cast<int>(pw::SymZone::Asym);
	const int twist = static_cast<int>(pw::SymZone::Twist);
	for (const int petals : { 1, 3, 5, 8, 12 }) {
		CAPTURE(petals);
		// THE FIRST UNIT IS THE LEAN ITSELF: at 0.3, every petal leans, and the same way; at -0.3, the other way.
		for (const double c : { 0.3, -0.3, 0.05, 1.0, -1.0 }) {
			CAPTURE(c);
			const pw::Symmetry sym = pw::symmetryOf(asym, c);
			CHECK(sym.asym == c); // straight: 0 to full over the first unit, its sign the coordinate's
			double most = 0.0;
			for (int j = 0; j < petals; ++j) {
				const double k = pw::petalOf(j, petals, 0.6, 0.12f, sym).skew;
				CAPTURE(j);
				CHECK(k * c > 0.0);                                               // non-zero, the common sign
				CHECK(std::fabs(k) >= 0.95 * std::fabs(c) * 0.7 / 1.3 - 1e-12);  // no petal far below the most
				CHECK(std::fabs(k) <= 0.95 * std::fabs(c) + 1e-12);
				most = std::max(most, std::fabs(k));
			}
			CHECK(most == doctest::Approx(0.95 * std::fabs(c)).epsilon(1e-12)); // the most-leaning at 0.95 x the lean
		}
		// AT FULL LEAN THE STRONGEST PETAL REACHES 0.95 OF ITS HALF-WIDTH, and each is within +-30% of the common lean.
		const pw::Symmetry full = pw::symmetryOf(asym, 1.0);
		for (int j = 0; j < petals; ++j) {
			const double tri = pw::petalTriangleOf(j, 5);
			const double vary = 1.0 + 0.3 * (2.0 * tri - 1.0);
			const double common = pw::petalOf(j, petals, 0.6, 0.12f, full).skew / vary; // the same for every petal
			CHECK(common == doctest::Approx(pw::petalOf(0, petals, 0.6, 0.12f, full).skew / (1.0 + 0.3 * (2.0 * pw::petalTriangleOf(0, 5) - 1.0))).epsilon(1e-12));
			CHECK(vary >= 0.7 - 1e-12);
			CHECK(vary <= 1.3 + 1e-12);
		}
		// COORDINATE 0: symmetric, exactly, for Asym and Twist.
		for (const int z : { asym, twist }) {
			const pw::Symmetry none = pw::symmetryOf(z, 0.0);
			CHECK(none.asym == 0.0);
			for (int j = 0; j < petals; ++j) {
				CHECK(pw::petalOf(j, petals, 0.6, 0.12f, none).skew == 0.0);
			}
		}
		// TWIST LEANS THE RING TOGETHER TOO, by the same law at its own rate: every petal one way at a modest coordinate.
		const pw::Symmetry tw = pw::symmetryOf(twist, 0.3);
		CHECK(tw.asym == 0.3);
		for (int j = 0; j < petals; ++j) {
			CHECK(pw::petalOf(j, petals, 0.6, 0.12f, tw).skew > 0.0);
		}
	}
	// PAST THE UNIT IT WANDERS, continuous at the unit, and reaches the other sign.
	CHECK(pw::leanOf(1.0 + 1.0e-9, pw::kPhiPowHalfDown) == doctest::Approx(1.0).epsilon(1e-6));
	bool flips = false;
	for (int i = 0; i < 4000; ++i) {
		flips = flips || pw::leanOf(1.0 + i * 0.01, pw::kPhiPowHalfDown) < -0.5;
	}
	CHECK(flips);
	// THE LEAN REACHES THE SOUND: at 0.3, a lean of the window's peak off every petal's centre, the same way.
	pw::Settings s = base();
	s.breeze = 0.6f;
	only(s, pw::Effect::Gate, 0.0f);
	rot(s, 0).petals = 5;
	rot(s, 0).symZone = asym;
	rot(s, 0).sym[static_cast<size_t>(asym)] = 0.3f;
	auto e = made(s);
	float l = 0.0f, r = 0.0f;
	e->tick();
	e->processStereo(&l, &r, 1);
	for (int j = 0; j < 5; ++j) {
		CHECK(e->petalForTest(0, j).skew > 0.0);
	}
}

TEST_CASE("Pinwheel's window is the petals' outline across each, at their Symmetry: 0 alike and even, each zone by value") {
	for (const int zone : { 0, 1, 2, 3, 4 }) {
		for (const double coord : { 0.0, 0.7, 3.3 }) {
			CAPTURE(zone);
			CAPTURE(coord);
			pw::Settings s = base();
			s.breeze = 0.6f;
			only(s, pw::Effect::Gate, 0.0f);
			rot(s, 0).edge = 0.5f;
			rot(s, 0).width = 0.6f;
			rot(s, 0).petals = 5;
			rot(s, 0).symZone = zone;
			rot(s, 0).sym[static_cast<size_t>(zone)] = static_cast<float>(coord);
			auto e = made(s);
			const pw::Symmetry sym = symmetryRestated(zone, static_cast<double>(static_cast<float>(coord)));
			double worst = 0.0;
			int inside = 0;
			for (int n = 0; n < 24000; ++n) {
				float l = 0.0f;
				float r = 0.0f;
				if (n % kTick == 0) {
					e->tick();
				}
				e->processStereo(&l, &r, 1);
				const double want = windowRestated(e->lastAngleForTest(0), 5, pw::petalWidthOf(0.6f), 0.5, sym, e->lastPassHzForTest(0));
				worst = std::max(worst, std::fabs(e->lastShapeForTest(0) - want));
				inside += want > 0.0 ? 1 : 0;
			}
			CHECK(inside > 1000);
			// 5e-5: a petal Symmetry's Edge zone pushes past 0.6 has the square's near-vertical sides (slope ~ 1 / 1e-3),
			// where the angle's float rounding (~1e-8 of a turn) moves the window by ~1e-5.
			CHECK(worst < 5e-5);
			// AT 0, EVERY PETAL ALIKE AND EVEN, exactly; past it, the zone's own differ and the rest do not.
			const pw::Petal p0 = e->petalForTest(0, 0);
			bool widths = false, edges = false, centres = false, skews = false;
			bool leansBoth = false;
			double lo = 0.0, hi = 0.0;
			for (int j = 0; j < 5; ++j) {
				const pw::Petal p = e->petalForTest(0, j);
				widths = widths || p.width != p0.width;
				edges = edges || p.edge != p0.edge;
				centres = centres || p.centre != (j + 0.5) / 5.0;
				skews = skews || p.skew != 0.0;
				lo = std::min(lo, p.skew);
				hi = std::max(hi, p.skew);
			}
			leansBoth = lo < 0.0 && hi > 0.0;
			if (coord == 0.0) {
				CHECK_FALSE(widths);
				CHECK_FALSE(edges);
				CHECK_FALSE(centres);
				CHECK_FALSE(skews); // symmetric, exactly
			}
			else {
				CHECK(widths == (zone == 0 || zone == 4));
				CHECK(edges == (zone == 1 || zone == 4));
				CHECK(centres == (zone == 2 || zone == 4));
				CHECK(skews == (zone == 3 || zone == 4)); // Twist includes Asym
				if (zone == 3) {
					CHECK_FALSE(leansBoth); // every petal one common way (the ring's lean), varied in amount only
					CHECK((lo < 0.0) != (hi > 0.0)); // one side only
				}
			}
		}
	}
}

TEST_CASE("Pinwheel's Filter Off is the sound itself, bit for bit, and no work; any other Type filters always, routed or not") {
	for (const bool routed : { false, true }) {
		for (const pw::FilterType type : { pw::FilterType::Off, pw::FilterType::LP, pw::FilterType::BP, pw::FilterType::HP }) {
			CAPTURE(routed);
			CAPTURE(static_cast<int>(type));
			pw::Settings s = base();
			s.breeze = 0.4f;
			only(s, pw::Effect::Gate, 0.0f); // nothing else acts
			eff(s, pw::Effect::Filter).route[0] = routed;
			eff(s, pw::Effect::Filter).v[pw::set::kType] = static_cast<float>(type);
			eff(s, pw::Effect::Filter).v[pw::set::kHz] = static_cast<float>(std::log2(40.0)); // LP at 40 Hz: near silence
			auto e = made(s);
			std::vector<float> in(48000);
			for (size_t i = 0; i < in.size(); ++i) {
				in[i] = static_cast<float>(0.4 * std::sin(2.0 * kPi * 3000.0 * static_cast<double>(i) / kSampleRate));
			}
			std::vector<float> l = in;
			std::vector<float> r = in;
			runTicked(*e, l, r);
			if (type == pw::FilterType::Off) {
				CHECK(l == in);
				CHECK(e->effectRunsForTest(pw::Effect::Filter) == 0u);
				continue;
			}
			CHECK(e->effectRunsForTest(pw::Effect::Filter) > 0u);
			double peak = 0.0;
			for (size_t i = 24000; i < l.size(); ++i) {
				peak = std::max(peak, static_cast<double>(std::fabs(l[i])));
			}
			if (type == pw::FilterType::LP && !routed) {
				CHECK(peak < 0.4 * 0.001); // a 3 kHz sine 6 octaves above a 40 Hz lowpass, petals or none
			}
			if (type == pw::FilterType::HP) {
				CHECK(peak > 0.39); // a highpass at 40 Hz passes it (and above, with the petals)
			}
		}
	}
}

namespace {

/// THE STEADY GAIN OF A FILTER held `octaves` from Cutoff, for a sine at `hz`: the peak over the last half second.
double filterGain(pw::FilterType type, double octaves, double cutoffHz, float reso, double hz) {
	pw::FilterDoes f;
	double peak = 0.0;
	const int n = static_cast<int>(kSampleRate);
	for (int i = 0; i < n; ++i) {
		double l = std::sin(2.0 * kPi * hz * i / kSampleRate);
		double r = l;
		f.process(l, r, octaves, type, cutoffHz, reso, kSampleRate);
		if (i > n / 2) {
			peak = std::max(peak, std::fabs(l));
		}
	}
	return peak;
}

/// THE TPT SVF's RESPONSE, restated: the analogue prototype at the bilinear-warped frequency.
double svfResponse(pw::FilterType type, double fc, double k, double f) {
	const double w = std::tan(kPi * f / kSampleRate) / std::tan(kPi * fc / kSampleRate);
	const double re = 1.0 - w * w;
	const double im = k * w;
	const double den = std::sqrt(re * re + im * im);
	switch (type) {
	case pw::FilterType::HP: return w * w / den;
	case pw::FilterType::BP: return k * w / den;
	default: return 1.0 / den;
	}
}

} // namespace

TEST_CASE("Pinwheel's static Filter answers as the SVF does at Cutoff; a full petal moves it to Cutoff x 2^(+-Depth), scaled by the overall Depth") {
	const double cutoff = 500.0;
	for (const float reso : { 0.0f, 0.4f }) {
		const double k = pw::shadeDampingOf(reso);
		for (const pw::FilterType type : { pw::FilterType::LP, pw::FilterType::BP, pw::FilterType::HP }) {
			for (const double f : { 125.0, 500.0, 2000.0 }) {
				CAPTURE(reso);
				CAPTURE(static_cast<int>(type));
				CAPTURE(f);
				CHECK(filterGain(type, 0.0, cutoff, reso, f) == doctest::Approx(svfResponse(type, cutoff, k, f)).epsilon(5e-3));
			}
		}
	}
	// A FULL PETAL AT DEPTH +-2: the cutoff two octaves up or down, the response there the SVF's own.
	for (const double octaves : { 2.0, -2.0 }) {
		pw::FilterDoes f;
		double l = 0.1;
		double r = 0.1;
		f.process(l, r, octaves, pw::FilterType::LP, cutoff, 0.0f, kSampleRate);
		CHECK(f.lastHz == doctest::Approx(cutoff * std::exp2(octaves)).epsilon(1e-9));
		const double k = pw::shadeDampingOf(0.0f);
		CHECK(filterGain(pw::FilterType::LP, octaves, cutoff, 0.0f, 1000.0)
		      == doctest::Approx(svfResponse(pw::FilterType::LP, cutoff * std::exp2(octaves), k, 1000.0)).epsilon(5e-3));
	}
	// IN THE ENGINE: under a petal, Cutoff x 2^(Depth x overall x shape) — positive opens, negative closes; the overall
	// Depth fader scales the movement, not the static filter.
	for (const float depth : { 2.0f, -2.0f }) {
		for (const float overall : { 1.0f, 0.5f }) {
			CAPTURE(depth);
			CAPTURE(overall);
			pw::Settings s = base();
			s.breeze = 0.5f;
			s.depth = overall;
			only(s, pw::Effect::Filter, depth);
			eff(s, pw::Effect::Filter).v[pw::set::kType] = static_cast<float>(pw::FilterType::LP);
			eff(s, pw::Effect::Filter).v[pw::set::kHz] = static_cast<float>(std::log2(cutoff));
			auto e = made(s);
			double worst = 0.0;
			int under = 0;
			int between = 0;
			for (int n = 0; n < 48000; ++n) {
				float l = 0.2f;
				float r = 0.2f;
				if (n % kTick == 0) {
					e->tick();
				}
				e->processStereo(&l, &r, 1);
				const double shape = e->lastDriveForTest(pw::Effect::Filter);
				const double want = cutoff * std::exp2(static_cast<double>(depth) * overall * shape);
				worst = std::max(worst, std::fabs(e->filterForTest().lastHz - want) / want);
				under += shape > 0.9 ? 1 : 0;
				between += shape == 0.0 ? 1 : 0;
			}
			CHECK(worst < 1e-5);
			CHECK(under > 100);
			CHECK(between > 1000); // and there it sat at Cutoff itself
		}
	}
}

TEST_CASE("Pinwheel's Filter Cutoff reads in Hz and kHz, and its Depth in octaves") {
	char out[32] = {};
	device::TextView view {};
	const auto hz = static_cast<size_t>(pw::Param::FilterHz);
	REQUIRE(pw::kTextOps.format(hz, std::log2(500.0), view, out, sizeof out));
	CHECK(std::string(out) == "500 Hz");
	REQUIRE(pw::kTextOps.format(hz, std::log2(2500.0), view, out, sizeof out));
	CHECK(std::string(out) == "2.50 kHz");
	REQUIRE(pw::kTextOps.format(hz, pw::kFilterHzLog2Max, view, out, sizeof out));
	CHECK(std::string(out) == "18.0 kHz");
	const auto depth = static_cast<size_t>(pw::Param::FilterDepth);
	REQUIRE(pw::kTextOps.format(depth, 3.0, view, out, sizeof out));
	CHECK(std::string(out) == "+3.0 oct");
	REQUIRE(pw::kTextOps.format(depth, -1.5, view, out, sizeof out));
	CHECK(std::string(out) == "-1.5 oct");
}

namespace {

/// A NOTE ON, at `at` samples into the next block.
void playNote(Engine& e, int key, int at) {
	device::NoteEvent on {};
	on.kind = device::NoteEvent::Kind::On;
	on.key = key;
	on.velocity = 0.8;
	on.timeSamples = at;
	e.queueNotes(&on, 1);
}

pw::Settings retrigBase() {
	pw::Settings s = base();
	s.breeze = 0.6f;
	rot(s, 0).mass = -2.0f;
	rot(s, 1).on = true;
	rot(s, 1).clutch = 1.0f;
	rot(s, 1).ratio = 4; // 2
	rot(s, 2).on = true;
	rot(s, 2).clutch = 0.0f; // free: its Ratio (1/2) unheard, so its offset is Phase, not Ratio x Phase
	rot(s, 2).ratio = 2;
	rot(s, 2).topRate = 1.0f;
	return s;
}

} // namespace

TEST_CASE("Pinwheel's Retrig: a note snaps rotor 1 to Phase, a locked rotor to Ratio x Phase, a free one to Phase; speeds carry on") {
	pw::Settings s = retrigBase();
	s.retrig = true;
	s.phase = 0.25f;
	auto e = made(s);
	runSilent(*e, 0.7);
	std::array<double, 3> before {};
	for (int k = 0; k < 3; ++k) {
		before[static_cast<size_t>(k)] = e->rotorForTest(k).s;
	}
	REQUIRE(before[0] > 0.1);
	playNote(*e, 60, 10);
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	for (int b = 0; b < 4 && e->retrigsForTest() == 0; ++b) {
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
		e->tick(); // the reset lands on the rotors' next computed sample
	}
	REQUIRE(e->retrigsForTest() == 1u);
	CHECK(e->retrigAngleForTest(0) == 0.25);
	CHECK(e->retrigAngleForTest(1) == 0.5); // Ratio 2 x Phase
	CHECK(e->retrigAngleForTest(2) == 0.25);
	// THE SPEEDS ARE NOT RESET: momentum carries through, only the angle snapped.
	for (int k = 0; k < 3; ++k) {
		CAPTURE(k);
		CHECK(e->rotorForTest(k).s == doctest::Approx(before[static_cast<size_t>(k)]).epsilon(0.02));
		CHECK(e->rotorForTest(k).s > 0.05);
	}
}

namespace {

/// A RETRIGGER LANDED: Retrig on with `mode`, the rotors turning, one note; ticked until the reset has reached the rotors
/// and the trace from it is full.
std::unique_ptr<Engine> retriggered(pw::RetrigMode mode, bool feedNotes, std::array<double, 3>& before,
                                    float* leastSpeedOut = nullptr) {
	pw::Settings s = retrigBase();
	s.retrig = true;
	s.retrigMode = static_cast<int>(mode);
	s.feedNotes = feedNotes;
	s.phase = 0.25f;
	auto e = made(s);
	runSilent(*e, 0.7);
	for (int k = 0; k < 3; ++k) {
		before[static_cast<size_t>(k)] = e->rotorForTest(k).s;
	}
	playNote(*e, 60, 10);
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	std::vector<float> speed(kTick, 0.0f);
	float least = 1.0f;
	for (int b = 0; b < 16; ++b) {
		e->tick();
		if (e->renderWindow(static_cast<size_t>(pw::Out::Speed), speed.data())) {
			least = std::min(least, *std::min_element(speed.begin(), speed.end()));
		}
		e->processStereo(l.data(), r.data(), kTick);
	}
	if (leastSpeedOut != nullptr) {
		*leastSpeedOut = least;
	}
	return e;
}

} // namespace

TEST_CASE("Pinwheel's Retrig Mode Restart: a note stops every rotor dead on the retrigger's sample, then each winds up by its own law from rest") {
	std::array<double, 3> before {};
	float leastSpeed = 1.0f;
	auto e = retriggered(pw::RetrigMode::Restart, false, before, &leastSpeed);
	REQUIRE(e->retrigsForTest() == 1u);
	REQUIRE(e->retrigTracedForTest() == Engine::kRetrigTrace);
	REQUIRE(before[0] > 0.1);
	REQUIRE(before[2] > 0.1);
	// THE ANGLES SNAP AS IN PHASE: rotor 1 and the free one at Phase, the locked one at Ratio x Phase.
	CHECK(e->retrigAngleForTest(0) == 0.25);
	CHECK(e->retrigAngleForTest(1) == 0.5);
	CHECK(e->retrigAngleForTest(2) == 0.25);
	// EXACTLY 0 ON THE RETRIGGER's SAMPLE, every rotor (the locked one following rotor 1's 0).
	for (int k = 0; k < 3; ++k) {
		CAPTURE(k);
		CHECK(e->retrigSpeedForTest(0, k) == 0.0);
	}
	// FROM REST BY THE FREE LAW, RESTATED one sample at a time on the drive the law saw (no Governor, no gust here):
	// s' = clamp(s + (D - c s - (1 - c) s^2 - kStatic) / M dt, 0, max(kMaxSpeed, s)).
	const double dt = 1.0 / kSampleRate;
	pw::Settings s = retrigBase();
	for (const int k : { 0, 2 }) {
		CAPTURE(k);
		const double mass = pw::massOf(rot(s, k).mass);
		const double c = pw::dragOf(rot(s, k).drag);
		double want = 0.0, worst = 0.0;
		for (int n = 1; n < Engine::kRetrigTrace; ++n) {
			CHECK(e->retrigKickForTest(n) == 0.0);
			want = std::clamp(want + pw::freeAccelOf(want, e->retrigDriveForTest(n), c, mass) * dt, 0.0,
			                  std::max(pw::kMaxSpeed, want));
			worst = std::max(worst, std::fabs(e->retrigSpeedForTest(n, k) - want));
		}
		CHECK(worst == 0.0);
		CHECK(e->retrigSpeedForTest(Engine::kRetrigTrace - 1, k) > 0.0); // it is winding up
		CHECK(e->retrigSpeedForTest(Engine::kRetrigTrace - 1, k) < 0.5 * before[static_cast<size_t>(k)]);
	}
	// THE LOCKED ROTOR FOLLOWS ROTOR 1: Ratio 2 x its turning, shared in its own Top.
	for (int n = 0; n < Engine::kRetrigTrace; ++n) {
		CHECK(e->retrigSpeedForTest(n, 1) * e->rotorForTest(1).topHz
		      == doctest::Approx(2.0 * e->retrigSpeedForTest(n, 0) * e->rotorForTest(0).topHz).epsilon(1e-12));
	}
	// THE SPEED OUTPUT READS THE STOP: exactly 0 on the retrigger's sample.
	CHECK(leastSpeed == 0.0f);
}

TEST_CASE("Pinwheel's Retrig Mode Restart with the Notes feed: the note's gust lands on the first sample from rest, not into the stop") {
	std::array<double, 3> before {};
	auto e = retriggered(pw::RetrigMode::Restart, true, before);
	REQUIRE(e->retrigsForTest() == 1u);
	CHECK(e->retrigSpeedForTest(0, 0) == 0.0);
	REQUIRE(e->retrigKickForTest(1) > 0.0);
	pw::Settings s = retrigBase();
	const double mass = pw::massOf(rot(s, 0).mass);
	const double c = pw::dragOf(rot(s, 0).drag);
	const double want = pw::freeAccelOf(0.0, e->retrigDriveForTest(1), c, mass) / kSampleRate + e->retrigKickForTest(1) / mass;
	CHECK(e->retrigSpeedForTest(1, 0) == want);
}

TEST_CASE("Pinwheel's Retrig Mode Phase: the speeds run through the note as they would with no note at all") {
	std::array<double, 3> before {};
	float leastSpeed = 0.0f;
	auto e = retriggered(pw::RetrigMode::Phase, false, before, &leastSpeed);
	CHECK(leastSpeed > 0.05f); // the Speed output never stops
	REQUIRE(e->retrigsForTest() == 1u);
	// THE SAME ENGINE WITH NO NOTE, run to the same sample: the speeds are those, to the bit.
	pw::Settings s = retrigBase();
	s.retrig = true;
	s.phase = 0.25f;
	auto ref = made(s);
	runSilent(*ref, 0.7);
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	while (ref->advancedForTest() < e->advancedForTest()) {
		ref->tick();
		ref->processStereo(l.data(), r.data(), kTick);
	}
	REQUIRE(ref->advancedForTest() == e->advancedForTest());
	for (int k = 0; k < 3; ++k) {
		CAPTURE(k);
		CHECK(e->rotorForTest(k).s == ref->rotorForTest(k).s);
		CHECK(e->retrigSpeedForTest(0, k) > 0.05);
	}
}

TEST_CASE("Pinwheel's Restart is as smooth as Phase: the gated output steps no more on a Restart than the crossfaded snap allows") {
	const auto run = [](bool note, pw::RetrigMode mode, double& maxStep) {
		pw::Settings s = base();
		s.breeze = 0.5f;
		s.retrig = true;
		s.retrigMode = static_cast<int>(mode);
		s.phase = 0.5f;
		only(s, pw::Effect::Gate, 1.0f);
		rot(s, 0).edge = 0.0f;
		rot(s, 0).width = 0.5f;
		rot(s, 0).petals = 1;
		rot(s, 0).topRate = -1.0f;
		auto e = made(s);
		runSilent(*e, 1.0);
		if (note) {
			playNote(*e, 60, 20);
		}
		maxStep = 0.0;
		float prev = 0.5f;
		for (int n = 0; n < 24000; ++n) {
			float l = 0.5f;
			float r = 0.5f;
			if (n % kTick == 0) {
				e->tick();
			}
			e->processStereo(&l, &r, 1);
			if (n > 0) {
				maxStep = std::max(maxStep, static_cast<double>(std::fabs(l - prev)));
			}
			prev = l;
		}
		REQUIRE(e->retrigsForTest() == (note ? 1u : 0u));
	};
	double natural = 0.0, phase = 0.0, restart = 0.0;
	run(false, pw::RetrigMode::Phase, natural);
	run(true, pw::RetrigMode::Phase, phase);
	run(true, pw::RetrigMode::Restart, restart);
	const double fadeSamples = std::lround(pw::kRetrigFadeSeconds * kSampleRate);
	CAPTURE(natural);
	CAPTURE(phase);
	CAPTURE(restart);
	MESSAGE("largest step: no note " << natural << ", Phase " << phase << ", Restart " << restart << ", fade bound "
	                                   << natural + 0.5 * 1.05 / fadeSamples);
	// THE STOP ADDS NO STEP OF ITS OWN: within the fade's own slope over the petals' natural slope, as the snap is.
	CHECK(restart <= natural + 0.5 * 1.05 / fadeSamples);
	CHECK(restart > natural); // it did land
}

TEST_CASE("Pinwheel without Retrig: a note does nothing to the phase — the angles run as with no note at all") {
	pw::Settings s = retrigBase();
	s.phase = 0.4f;
	eff(s, pw::Effect::Filter).v[pw::set::kKey] = 1.0f; // a note listener, so the note is heard (and the Filter is Off)
	auto a = made(s);
	auto b = made(s);
	runSilent(*a, 0.5);
	runSilent(*b, 0.5);
	playNote(*b, 60, 5);
	double worst = 0.0;
	for (int n = 0; n < 24000; ++n) {
		float al = 0.0f, ar = 0.0f, bl = 0.0f, br = 0.0f;
		if (n % kTick == 0) {
			a->tick();
			b->tick();
		}
		a->processStereo(&al, &ar, 1);
		b->processStereo(&bl, &br, 1);
		for (int k = 0; k < 3; ++k) {
			worst = std::max(worst, std::fabs(a->lastAngleForTest(k) - b->lastAngleForTest(k)));
		}
	}
	CHECK(worst == 0.0);
	CHECK(b->retrigsForTest() == 0u);
}

TEST_CASE("Pinwheel's Phase turns the whole pattern by exactly its value: Phase for rotor 1 and a free rotor, Ratio x Phase for a locked one") {
	pw::Settings s = retrigBase();
	auto a = made(s);
	s.phase = 0.3f;
	auto b = made(s);
	double worst = 0.0;
	const double ph = static_cast<double>(0.3f);
	const auto wrapDiff = [](double x, double y) { return std::fabs(wrapHalf(x - y)); };
	for (int n = 0; n < 48000; ++n) {
		float al = 0.0f, ar = 0.0f, bl = 0.0f, br = 0.0f;
		if (n % kTick == 0) {
			a->tick();
			b->tick();
		}
		a->processStereo(&al, &ar, 1);
		b->processStereo(&bl, &br, 1);
		worst = std::max(worst, wrapDiff(b->lastAngleForTest(0), a->lastAngleForTest(0) + ph));
		worst = std::max(worst, wrapDiff(b->lastAngleForTest(1), a->lastAngleForTest(1) + 2.0 * ph));
		worst = std::max(worst, wrapDiff(b->lastAngleForTest(2), a->lastAngleForTest(2) + ph));
	}
	CHECK(worst < 2e-6); // the angles are published as floats
	CHECK(a->rotorForTest(0).s > 0.1);
}

TEST_CASE("Pinwheel's retrigger is crossfaded: the gated output never steps by more than the fade allows, though the jump is large") {
	const auto run = [](bool note, double& maxStep, uint32_t& landed) {
		pw::Settings s = base();
		s.breeze = 0.5f;
		s.retrig = true;
		s.phase = 0.5f; // the reset lands half a turn away: a petal for a gap
		only(s, pw::Effect::Gate, 1.0f);
		rot(s, 0).edge = 0.0f;
		rot(s, 0).width = 0.5f;
		rot(s, 0).petals = 1;
		rot(s, 0).topRate = -1.0f; // slow: a turn every half bar, so the petals' own slope is gentle
		auto e = made(s);
		runSilent(*e, 1.0);
		if (note) {
			playNote(*e, 60, 20);
		}
		maxStep = 0.0;
		float prev = 0.5f;
		for (int n = 0; n < 24000; ++n) {
			float l = 0.5f;
			float r = 0.5f;
			if (n % kTick == 0) {
				e->tick();
			}
			e->processStereo(&l, &r, 1);
			if (n > 0) {
				maxStep = std::max(maxStep, static_cast<double>(std::fabs(l - prev)));
			}
			prev = l;
		}
		landed = e->retrigsForTest();
	};
	double natural = 0.0, withNote = 0.0;
	uint32_t n0 = 0, n1 = 0;
	run(false, natural, n0);
	run(true, withNote, n1);
	REQUIRE(n0 == 0u);
	REQUIRE(n1 == 1u);
	const double fadeSamples = std::lround(pw::kRetrigFadeSeconds * kSampleRate);
	// THE FADE's OWN SLOPE: at most the whole gate's swing (0.5) over the fade, plus the petals' own slope.
	CHECK(withNote <= natural + 0.5 * 1.05 / fadeSamples);
	CHECK(withNote > natural); // the retrigger did move the pattern
}

namespace {

/// A SAW AT `hz`, amplitude 0.5 — harmonics to tempt an octave error.
double sawAt(double hz, int n) {
	const double t = hz * n / kSampleRate;
	return 0.5 * (2.0 * (t - std::floor(t)) - 1.0);
}

} // namespace

TEST_CASE("Pinwheel's crown ear hears known pitches to within a few cents, with high confidence: saws and a sine") {
	for (const double hz : { 82.41, 110.0, 220.0, 440.0, 659.25, 880.0 }) {
		CAPTURE(hz);
		pw::PitchFollower ear;
		ear.prepare(kSampleRate);
		for (int n = 0; n < 24000; ++n) {
			ear.push(sawAt(hz, n));
		}
		CHECK(ear.hz() == doctest::Approx(hz).epsilon(0.003)); // ~5 cents
		CHECK(ear.confidence() > 0.8);
	}
	pw::PitchFollower ear;
	ear.prepare(kSampleRate);
	for (int n = 0; n < 24000; ++n) {
		ear.push(0.3 * std::sin(2.0 * kPi * 300.0 * n / kSampleRate));
	}
	CHECK(ear.hz() == doctest::Approx(300.0).epsilon(0.003));
	CHECK(ear.confidence() > 0.9);
}

TEST_CASE("Pinwheel's crown ear hears a dubstep sub at 30 Hz, a tanh-driven saw, and the lower, stronger note of a chord") {
	const auto listen = [](auto&& wave, int samples, double& hz, double& confidence) {
		pw::PitchFollower ear;
		ear.prepare(kSampleRate);
		for (int n = 0; n < samples; ++n) {
			ear.push(wave(n));
		}
		hz = ear.hz();
		confidence = ear.confidence();
	};
	double hz = 0.0, c = 0.0;
	// DOWN TO 30 Hz: saws, and a sine sub.
	for (const double f : { 30.0, 36.71, 41.2 }) {
		CAPTURE(f);
		listen([&](int n) { return sawAt(f, n); }, 48000, hz, c);
		CHECK(hz == doctest::Approx(f).epsilon(0.004));
		CHECK(c > 0.8);
	}
	listen([](int n) { return 0.6 * std::sin(2.0 * kPi * 32.7 * n / kSampleRate); }, 48000, hz, c);
	CHECK(hz == doctest::Approx(32.7).epsilon(0.004));
	CHECK(c > 0.8);
	// A DRIVEN SAW: tanh(4 x saw), a distorted bass.
	for (const double f : { 55.0, 110.0 }) {
		CAPTURE(f);
		listen([&](int n) { return std::tanh(4.0 * 2.0 * sawAt(f, n)); }, 36000, hz, c);
		CHECK(hz == doctest::Approx(f).epsilon(0.004));
		CHECK(c > 0.6);
	}
	// A CHORD: A2 strong, C#3 weaker — the lower, stronger note, with usable confidence.
	listen([](int n) { return sawAt(110.0, n) + 0.4 * sawAt(138.59, n); }, 36000, hz, c);
	CHECK(hz == doctest::Approx(110.0).epsilon(0.01));
	CHECK(c > 0.3);
}

TEST_CASE("Pinwheel's crown ear holds a clear pitch's confidence for kPitchHoldSeconds after it stops, then lets it fall") {
	pw::PitchFollower ear;
	ear.prepare(kSampleRate);
	for (int n = 0; n < 36000; ++n) {
		ear.push(sawAt(110.0, n));
	}
	const double clear = ear.confidence();
	REQUIRE(clear > 0.8);
	// SILENCE: the window empties within ~0.1 s, yet the confidence holds to the hold's end...
	const int hold = static_cast<int>(pw::kPitchHoldSeconds * kSampleRate);
	double lowest = 1.0;
	for (int n = 0; n < hold - static_cast<int>(0.03 * kSampleRate); ++n) {
		ear.push(0.0);
		lowest = std::min(lowest, ear.confidence());
	}
	CHECK(lowest > 0.95 * clear);
	CHECK(ear.rawConfidenceForTest() == 0.0); // nothing is heard: only the hold keeps it
	// ...then falls, over its own smoothing, to nothing.
	for (int n = 0; n < static_cast<int>(0.3 * kSampleRate); ++n) {
		ear.push(0.0);
	}
	CHECK(ear.confidence() < 0.01);
	CHECK(ear.hz() == doctest::Approx(110.0).epsilon(0.004)); // the pitch held throughout
	// THE SOFT CONFIDENCE ITSELF: smoothstep from kPitchDoubt (0) to kPitchSure (1).
	CHECK(pw::pitchConfidenceOf(pw::kPitchDoubt) == 0.0);
	CHECK(pw::pitchConfidenceOf(pw::kPitchSure) == 1.0);
	CHECK(pw::pitchConfidenceOf(0.5 * (pw::kPitchDoubt + pw::kPitchSure)) == doctest::Approx(0.5).epsilon(1e-12));
}

TEST_CASE("Pinwheel's crown ring law: none at 0, a full AM at 50% dipping to silence once a cycle, a true ring at 100% with the carrier gone") {
	for (const double t : { 0.0, 0.1, 0.25, 0.5, 0.8 }) {
		const double c = std::cos(2.0 * kPi * t);
		CHECK(pw::crownGainOf(t, 0.0) == 1.0);
		CHECK(pw::crownGainOf(t, 0.5) == doctest::Approx(0.5 * (1.0 + c)).epsilon(1e-12));
		CHECK(pw::crownGainOf(t, 1.0) == doctest::Approx(c).epsilon(1e-12));
	}
	CHECK(pw::crownGainOf(0.5, 0.5) == doctest::Approx(0.0).epsilon(1e-12)); // AM: silent at the trough
	// THE CARRIER GONE AT 100%: a steady tone rung at 1 kHz has no energy left at its own frequency.
	const auto atFreq = [](double amount, double hz) {
		double re = 0.0, im = 0.0;
		for (int n = 0; n < 48000; ++n) {
			const double x = std::sin(2.0 * kPi * 220.0 * n / kSampleRate) * pw::crownGainOf(1000.0 * n / kSampleRate, amount);
			re += x * std::cos(2.0 * kPi * hz * n / kSampleRate);
			im += x * std::sin(2.0 * kPi * hz * n / kSampleRate);
		}
		return std::sqrt(re * re + im * im) / 24000.0;
	};
	CHECK(atFreq(0.0, 220.0) == doctest::Approx(1.0).epsilon(1e-3));
	CHECK(atFreq(0.5, 220.0) == doctest::Approx(0.5).epsilon(1e-3));
	CHECK(atFreq(1.0, 220.0) < 1e-3);
	CHECK(atFreq(1.0, 1220.0) == doctest::Approx(0.5).epsilon(1e-3)); // the sidebands, at f +- 1 kHz
	CHECK(atFreq(1.0, 780.0) == doctest::Approx(0.5).epsilon(1e-3));
	CHECK(pw::kCrownDepthDefault == 0.7);
	CHECK(pw::Settings {}.crownDepth == 0.7f);
	CHECK(pw::Settings {}.depth == 1.0f); // the overall Depth at its default does not shrink the crown
}

TEST_CASE("Pinwheel's crown ear fades on noise and on silence, holding its last clear pitch, rather than jumping") {
	pw::PitchFollower ear;
	ear.prepare(kSampleRate);
	for (int n = 0; n < 24000; ++n) {
		ear.push(sawAt(220.0, n));
	}
	REQUIRE(ear.confidence() > 0.8);
	uint32_t x = 12345u;
	const auto noise = [&] {
		x = x * 1664525u + 1013904223u;
		return (static_cast<double>(x >> 8) / 16777216.0 * 2.0 - 1.0) * 0.5;
	};
	// THE EAR's WINDOW (its decimated samples and longest lag, ~100 ms) still holds the saw at first, and the HOLD keeps
	// what the saw reached for kPitchHoldSeconds: past both, on noise, the confidence only falls.
	for (int n = 0; n < static_cast<int>((0.12 + pw::kPitchHoldSeconds) * kSampleRate); ++n) {
		ear.push(noise());
	}
	const double held = ear.hz();
	double was = ear.confidence();
	bool fell = true;
	double rawWorst = 0.0;
	for (int n = 0; n < 14400; ++n) { // 0.3 s more of white noise
		ear.push(noise());
		rawWorst = std::max(rawWorst, ear.rawConfidenceForTest());
		if (n % 512 == 0) {
			fell = fell && ear.confidence() <= was + 1.0e-12; // never rising on noise
			was = ear.confidence();
		}
	}
	CHECK(fell);
	CHECK(ear.confidence() < 0.05);
	CHECK(rawWorst < 0.05); // white noise: no clear dip
	CHECK(ear.hz() == held); // held, not jumped
	// SILENCE: nothing heard at all.
	pw::PitchFollower quiet;
	quiet.prepare(kSampleRate);
	for (int n = 0; n < 24000; ++n) {
		quiet.push(0.0);
	}
	CHECK(quiet.confidence() == 0.0);
	CHECK(quiet.hz() == 0.0);
}

TEST_CASE("Pinwheel's crown turns at the heard pitch x Ratio and rings the sound by 1 - Depth x its window; the Crown output is that window") {
	pw::Settings s = base();
	only(s, pw::Effect::Gate, 0.0f); // nothing else acts
	s.crownOn = true;
	s.crownNum = 2; // 2 : 1, an octave up
	s.crownDen = 1;
	s.crownDepth = 0.5f;
	auto e = made(s);
	double worstRing = 0.0;
	double worstOut = 0.0;
	int minima = 0;
	std::array<float, kTick> w {};
	std::vector<float> windows;
	for (int b = 0; b < 48000 / kTick; ++b) {
		e->tick();
		REQUIRE(e->renderWindow(static_cast<size_t>(pw::Out::Crown), w.data()));
		for (int i = 0; i < kTick; ++i) {
			const int n = b * kTick + i;
			const float in = static_cast<float>(sawAt(220.0, n));
			float l = in;
			float r = in;
			e->processStereo(&l, &r, 1);
			worstOut = std::max(worstOut, std::fabs(static_cast<double>(w[static_cast<size_t>(i)]) - e->lastCrownForTest()));
			// THE RING LAW, RESTATED: the sound x ((1 - e) + e cos 2 pi turn), e = Depth x overall x confidence.
			const double amount = 0.5 * static_cast<double>(static_cast<float>(e->lastCrownConfidenceForTest()));
			const double gain = (1.0 - amount) + amount * std::cos(2.0 * kPi * e->lastCrownAngleForTest());
			worstRing = std::max(worstRing, std::fabs(static_cast<double>(l) - static_cast<double>(in) * gain));
			if (n >= 24000) {
				windows.push_back(w[static_cast<size_t>(i)]);
			}
		}
	}
	CHECK(worstOut == 0.0);
	CHECK(worstRing < 1e-6);
	CHECK(e->crownHzForTest() == doctest::Approx(440.0).epsilon(0.003));
	// THE WINDOW, RESTATED: confidence x (1 - cos 2 pi turn) / 2 — on a sound with noise in it, so the confidence is
	// well under 1 and a window that ignored it would show.
	pw::Settings n = s;
	auto g = made(n);
	uint32_t x = 99u;
	double worstWindow = 0.0;
	double lowest = 1.0;
	for (int i = 0; i < 48000; ++i) {
		x = x * 1664525u + 1013904223u;
		const float in = static_cast<float>(sawAt(220.0, i) + 0.9 * (static_cast<double>(x >> 8) / 16777216.0 * 2.0 - 1.0));
		float l = in;
		float r = in;
		if (i % kTick == 0) {
			g->tick();
		}
		g->processStereo(&l, &r, 1);
		const double c = static_cast<double>(static_cast<float>(g->lastCrownConfidenceForTest()));
		const double want = c * 0.5 * (1.0 - std::cos(2.0 * kPi * g->lastCrownAngleForTest()));
		worstWindow = std::max(worstWindow, std::fabs(g->lastCrownForTest() - want));
		if (i > 24000 && c > 0.0) {
			lowest = std::min(lowest, c);
		}
	}
	CHECK(worstWindow < 1e-6);
	CHECK(lowest < 0.95); // the noise does make it doubt
	// THE RING's RATE, counted: its window's troughs over the last half second, 440 a second.
	for (size_t i = 1; i + 1 < windows.size(); ++i) {
		minima += windows[i] < windows[i - 1] && windows[i] <= windows[i + 1] ? 1 : 0;
	}
	CHECK(std::abs(minima - 220) <= 3);
	CHECK(*std::max_element(windows.begin(), windows.end()) > 0.8f); // a clear pitch: a deep ring
}

TEST_CASE("Pinwheel's Track Pitch moves a rotor's Top with the pitch heard in the sound: Top x pitch / middle C") {
	pw::Settings s = base();
	rot(s, 0).track = static_cast<int>(pw::Track::Pitch);
	auto e = made(s);
	Capture cap;
	e->setReadingsSink(device::ReadingsSink { &cap, &Capture::publish });
	std::vector<float> l(24000), r(24000);
	for (int n = 0; n < 24000; ++n) {
		l[static_cast<size_t>(n)] = r[static_cast<size_t>(n)] = static_cast<float>(sawAt(220.0, n));
	}
	runTicked(*e, l, r);
	REQUIRE(cap.values.size() == static_cast<size_t>(pw::Reading::kCount));
	CHECK(cap.values[static_cast<size_t>(pw::Reading::PitchHz)] == doctest::Approx(220.0).epsilon(0.003));
	CHECK(cap.values[pw::rotorReading(0, pw::RotorReading::TopHz)] == doctest::Approx(2.0 * 220.0 / pw::kTrackRefHz).epsilon(0.004));
	// THE EAR SLEEPS WHILE NOTHING HEARS IT: no crown, no Pitch track.
	pw::Settings q = base();
	auto f = made(q);
	std::vector<float> l2 = l, r2 = r;
	runTicked(*f, l2, r2);
	CHECK(f->earForTest().hz() == 0.0);
}

TEST_CASE("Pinwheel's Repeat Decay, Pitch and Reverse: each repeat (1 - Decay)^k as loud, read at 2^(Pitch / 12) a sample, backwards with Reverse") {
	const int slice = 1000;
	const int seam = static_cast<int>(std::lround(pw::kRepeatSeamSeconds * kSampleRate));
	const auto x = [](int n) { return static_cast<double>(static_cast<float>(1.0e-4 * n)); }; // as the line stores it
	const auto run = [&](float decay, float pitch, bool reverse, auto&& check) {
		auto rd = std::make_unique<pw::RepeatDoes>();
		for (int n = 0; n < 6 * slice; ++n) {
			double l = 1.0e-4 * n;
			double r = l;
			rd->process(l, r, 1.0, slice, 1.0, kSampleRate, decay, pitch, reverse);
			check(n, rd->lastRollForTest(), rd->lastLoop);
		}
	};
	// THE LIVE PASS IS THE SOUND, whatever the settings.
	double worst = 0.0;
	run(0.5f, 7.0f, true, [&](int n, double roll, int loop) {
		if (n < slice) {
			worst = std::max(worst, std::fabs(roll - x(n)));
			CHECK(loop == 0);
		}
	});
	CHECK(worst < 1e-12);
	// DECAY 0.5: repeat k is 0.5^k of the slice, sample for sample (past each seam).
	worst = 0.0;
	run(0.5f, 0.0f, false, [&](int n, double roll, int loop) {
		const int i = n % slice;
		if (n >= slice && i >= seam) {
			worst = std::max(worst, std::fabs(roll - std::pow(0.5, n / slice) * x(i)));
			CHECK(loop == n / slice);
		}
	});
	CHECK(worst < 1e-12);
	// PITCH +12: twice as fast — each repeat lasts half the slice and reads every second sample.
	worst = 0.0;
	int loops = 0;
	run(0.0f, 12.0f, false, [&](int n, double roll, int loop) {
		if (n < slice) {
			return;
		}
		const int jj = (n - slice) % (slice / 2);
		loops = std::max(loops, loop);
		if (jj >= seam && jj < slice / 2 - seam) {
			worst = std::max(worst, std::fabs(roll - x(2 * jj)));
		}
	});
	CHECK(worst < 1e-12);
	CHECK(loops == 10); // five slices of repeats, two a slice
	// PITCH -12: half as fast, linearly between samples.
	worst = 0.0;
	run(0.0f, -12.0f, false, [&](int n, double roll, int) {
		if (n < slice) {
			return;
		}
		const int jj = (n - slice) % (2 * slice);
		if (jj >= seam && jj < 2 * slice - seam) {
			const double pos = 0.5 * jj;
			const int p0 = static_cast<int>(pos);
			worst = std::max(worst, std::fabs(roll - (x(p0) + (pos - p0) * (x(p0 + 1) - x(p0)))));
		}
	});
	CHECK(worst < 1e-12);
	// REVERSE: the slice backwards.
	worst = 0.0;
	run(0.0f, 0.0f, true, [&](int n, double roll, int) {
		if (n < slice) {
			return;
		}
		const int jj = (n - slice) % slice;
		if (jj >= seam && jj < slice - seam) {
			worst = std::max(worst, std::fabs(roll - x(slice - 1 - jj)));
		}
	});
	CHECK(worst < 1e-12);
}

TEST_CASE("Pinwheel's Crush Jitter wobbles each hold within half again of the rate's, from the Seed; Tone lowpasses the crushed sound") {
	const int base = pw::crushHoldOf(1.0); // rate only, all the way
	REQUIRE(base == 16);
	const auto holds = [&](float jitter, uint64_t seed) {
		pw::CrushDoes c;
		c.rng = seed;
		std::vector<int> out;
		for (int n = 0; n < 20000; ++n) {
			double l = 0.3;
			double r = 0.3;
			const int was = c.left;
			c.process(l, r, 1.0, 1.0, 1.0f, jitter, 1.0f, kSampleRate);
			if (c.left > was || was <= 0) {
				out.push_back(c.lastHold);
			}
		}
		return out;
	};
	const std::vector<int> steady = holds(0.0f, 7);
	CHECK(std::all_of(steady.begin(), steady.end(), [&](int h) { return h == base; }));
	const std::vector<int> wobbly = holds(1.0f, 7);
	REQUIRE(wobbly.size() > 500);
	double mean = 0.0;
	int lo = 1000, hi = 0;
	for (const int h : wobbly) {
		mean += h;
		lo = std::min(lo, h);
		hi = std::max(hi, h);
	}
	mean /= static_cast<double>(wobbly.size());
	CHECK(lo >= base / 2);
	CHECK(hi <= base + base / 2);
	CHECK(hi - lo >= base / 2); // it does wobble
	CHECK(mean == doctest::Approx(base).epsilon(0.05));
	CHECK(holds(1.0f, 7) == wobbly); // the same seed, the same wobble
	CHECK(holds(1.0f, 8) != wobbly);
	// TONE: the crushed sound through a one-pole at crushToneHzOf(Tone), restated; at the top, bypassed exactly.
	for (const float tone : { 1.0f, 0.5f, 0.1f }) {
		CAPTURE(tone);
		pw::CrushDoes c;
		double y = 0.0;
		double worst = 0.0;
		for (int n = 0; n < 4000; ++n) {
			const double in = 0.7 * std::sin(2.0 * kPi * 300.0 * n / kSampleRate);
			double l = in;
			double r = in;
			c.process(l, r, 1.0, 1.0, 0.0f, 0.0f, tone, kSampleRate); // bits only: each sample on the 3-bit grid
			const double q = 0.25 * std::round(in / 0.25);
			if (tone >= 1.0f) {
				y = q;
			}
			else {
				y += (1.0 - std::exp(-2.0 * kPi * 18000.0 * std::exp2(-8.0 * (1.0 - tone)) / kSampleRate)) * (q - y);
			}
			if (n > 0) {
				worst = std::max(worst, std::fabs(l - y));
			}
		}
		CHECK(worst < 1e-12);
	}
}

TEST_CASE("Pinwheel's Filter Drive feeds the filter tanh(g x) / g under a petal and nothing between; Key moves Cutoff with the note") {
	// DRIVE: the same as an undriven filter fed the driven sound, to the bit, through petals coming and going.
	pw::FilterDoes driven;
	pw::FilterDoes plain;
	double worst = 0.0;
	for (int n = 0; n < 8000; ++n) {
		const double in = 0.8 * std::sin(2.0 * kPi * 200.0 * n / kSampleRate);
		const double shape = (n / 500) % 2 == 0 ? 0.0 : 1.0;
		double l = in;
		double r = in;
		driven.process(l, r, shape, pw::FilterType::LP, 1024.0, 0.3f, kSampleRate, 0.7f);
		double pl = pw::driveOf(in, 0.7f);
		double pr = pl;
		plain.process(pl, pr, shape, pw::FilterType::LP, 1024.0, 0.3f, kSampleRate, 0.0f);
		worst = std::max(worst, std::fabs(l - pl));
	}
	CHECK(worst == 0.0);
	CHECK(pw::driveOf(0.8, 0.7f) < 0.8 * 0.8); // it does saturate
	{
		pw::FilterDoes f; // OFF: nothing, Drive or not
		double l = 0.6;
		double r = 0.6;
		f.process(l, r, 1.0, pw::FilterType::Off, 1024.0, 0.3f, kSampleRate, 1.0f);
		CHECK(l == 0.6);
	}
	// KEY: with a note played, Cutoff x 2^((note - 60) / 12), and the engine filters there.
	CHECK(pw::keyedCutoffHzOf(500.0, true, 72) == doctest::Approx(1000.0).epsilon(1e-12));
	CHECK(pw::keyedCutoffHzOf(500.0, true, -1) == 500.0);
	CHECK(pw::keyedCutoffHzOf(500.0, false, 72) == 500.0);
	pw::Settings s = base();
	s.breeze = 0.5f;
	only(s, pw::Effect::Filter, 1.0f);
	eff(s, pw::Effect::Filter).v[pw::set::kKey] = 1.0f;
	eff(s, pw::Effect::Filter).v[pw::set::kType] = static_cast<float>(pw::FilterType::LP);
	eff(s, pw::Effect::Filter).v[pw::set::kHz] = static_cast<float>(std::log2(500.0));
	auto e = made(s);
	device::NoteEvent on {};
	on.kind = device::NoteEvent::Kind::On;
	on.key = 72;
	on.velocity = 0.8;
	on.timeSamples = 10;
	e->queueNotes(&on, 1);
	{
		std::vector<float> bl(kTick, 0.2f);
		std::vector<float> br = bl;
		e->tick();
		e->processStereo(bl.data(), br.data(), kTick); // the note lands in this block, as on the Track case
	}
	double keyedWorst = 0.0;
	int under = 0;
	for (int n = kTick; n < 48000; ++n) {
		float l = 0.2f;
		float r = 0.2f;
		if (n % kTick == 0) {
			e->tick();
		}
		e->processStereo(&l, &r, 1);
		const double u = e->lastDriveForTest(pw::Effect::Filter);
		if (u > 0.0) {
			++under;
			const double want = pw::filterHzOf(1000.0, 1.0 * u, kSampleRate); // Depth 1 octave (`only`), keyed an octave up
			keyedWorst = std::max(keyedWorst, std::fabs(e->filterForTest().lastHz - want) / want);
		}
	}
	CHECK(under > 1000);
	CHECK(keyedWorst < 1e-5);
}

TEST_CASE("Pinwheel's Gate Invert, Smooth and Duck: 1 - Depth x drive, the drive the window's one-pole, inverted, the depth by the sound's wind") {
	const auto gain = [](pw::GateDoes& g, double shape, double depth, bool inv, float smooth, float duck, double wind) {
		double l = 1.0;
		double r = 1.0;
		g.process(l, r, shape, depth, inv, smooth, duck, wind, kSampleRate);
		return l;
	};
	// PLAIN: 1 - Depth x window, as before.
	pw::GateDoes g;
	CHECK(gain(g, 0.6, 0.5, false, 0.0f, 0.0f, 0.3) == doctest::Approx(1.0 - 0.5 * 0.6).epsilon(1e-15));
	// INVERT: cut between petals, open under them.
	CHECK(gain(g, 0.0, 0.8, true, 0.0f, 0.0f, 0.3) == doctest::Approx(0.2).epsilon(1e-15));
	CHECK(gain(g, 1.0, 0.8, true, 0.0f, 0.0f, 0.3) == doctest::Approx(1.0).epsilon(1e-15));
	CHECK(gain(g, 0.25, 0.8, true, 0.0f, 0.0f, 0.3) == doctest::Approx(1.0 - 0.8 * 0.75).epsilon(1e-15));
	// DUCK: the depth x (1 - Duck + Duck x wind).
	CHECK(gain(g, 1.0, 0.8, false, 0.0f, 1.0f, 0.25) == doctest::Approx(1.0 - 0.8 * 0.25).epsilon(1e-15));
	CHECK(gain(g, 1.0, 0.8, false, 0.0f, 0.5f, 0.25) == doctest::Approx(1.0 - 0.8 * 0.625).epsilon(1e-15));
	CHECK(gain(g, 1.0, 0.8, false, 0.0f, 1.0f, 2.0) == doctest::Approx(0.2).epsilon(1e-15)); // the wind to 1
	// SMOOTH: a step in the window reaches the drive as 1 - (1 - c)^n, c the one-pole's step at Smooth x 20 ms.
	pw::GateDoes s;
	const float smooth = 0.5f;
	const double c = 1.0 - std::exp(-1.0 / (0.5 * pw::kGateSmoothSeconds * kSampleRate));
	double worst = 0.0;
	for (int n = 1; n <= 2000; ++n) {
		const double got = gain(s, 1.0, 1.0, false, smooth, 0.0f, 0.0);
		worst = std::max(worst, std::fabs(got - std::pow(1.0 - c, n)));
	}
	CHECK(worst < 1e-12);
}

TEST_CASE("Pinwheel's Pan Width narrows the side by Width x Depth x window before the throw") {
	for (const float width : { 0.0f, 0.5f, 1.0f }) {
		CAPTURE(width);
		pw::PanDoes p;
		double l = 1.0;
		double r = 0.0;
		p.process(l, r, 1.0, 1.0, 0.0f, width); // no throw: Spread 0
		CHECK(l == doctest::Approx(0.5 + 0.5 * (1.0 - width)).epsilon(1e-15));
		CHECK(r == doctest::Approx(0.5 - 0.5 * (1.0 - width)).epsilon(1e-15));
	}
	pw::PanDoes p;
	double l = 1.0;
	double r = 0.0;
	p.process(l, r, 0.5, 0.6, 0.0f, 1.0f);
	CHECK(l == doctest::Approx(0.5 + 0.5 * (1.0 - 0.3)).epsilon(1e-15));
}

TEST_CASE("Pinwheel's Pan: each pass throws the sound the other way by Depth x Spread x the window, at equal power") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	only(s, pw::Effect::Pan, 1.0f);
	eff(s, pw::Effect::Pan).v[pw::set::kSpread] = 0.5f;
	rot(s, 0).edge = 0.0f;
	auto e = made(s);
	const Ticked t = runWindowed(*e, pw::Out::Rotor1, 1000, 0.5f, 0.1f);
	double worst = 0.0;
	int lefts = 0, rights = 0;
	const auto want = [](double p, bool leftEar) {
		const pw::PanGains g = pw::panGainsOf(p);
		const double x = leftEar ? 0.5 : 0.1;
		return (leftEar ? g.left : g.right) * (x + std::fabs(p) * (0.3 - x));
	};
	for (size_t i = 0; i < t.window.size(); ++i) {
		const double p = 0.5 * t.window[i];
		const double errR = std::max(std::fabs(t.left[i] - want(p, true)), std::fabs(t.right[i] - want(p, false)));
		const double errL = std::max(std::fabs(t.left[i] - want(-p, true)), std::fabs(t.right[i] - want(-p, false)));
		worst = std::max(worst, std::min(errR, errL));
		if (t.window[i] > 0.9f) {
			lefts += t.left[i] > 2.0f * t.right[i] ? 1 : 0;
			rights += t.right[i] > 0.5f * t.left[i] ? 1 : 0;
		}
	}
	CHECK(worst < 1e-6);
	CHECK(lefts > 50);
	CHECK(rights > 50);
}

TEST_CASE("Pinwheel's Crush: bits only, each sample on the 3-bit grid at that sample; rate only, a held sound off the grid") {
	const auto run = [](float balance, int& whole, int& quantised, int& heldRaw) {
		pw::Settings s = base();
		s.breeze = 0.3f;
		rot(s, 0).topRate = 1.0f;
		only(s, pw::Effect::Crush, 1.0f);
		eff(s, pw::Effect::Crush).v[pw::set::kBalance] = balance;
		rot(s, 0).edge = 1.0f;
		rot(s, 0).width = 0.9f;
		rot(s, 0).petals = 1;
		auto e = made(s);
		whole = quantised = heldRaw = 0;
		std::vector<float> ins;
		int run1 = 0;
		for (int n = 0; n < 4 * 48000; ++n) {
			const float in = static_cast<float>(0.7 * std::sin(2.0 * kPi * 200.0 * n / kSampleRate));
			ins.push_back(in);
			float l = in;
			float r = in;
			if (n % kTick == 0) {
				e->tick();
			}
			e->processStereo(&l, &r, 1);
			run1 = e->lastShapeForTest(0) > 0.97 ? run1 + 1 : 0;
			if (run1 <= 20) {
				continue;
			}
			++whole;
			quantised += l == static_cast<float>(0.25 * std::round(static_cast<double>(in) / 0.25)) ? 1 : 0;
			for (size_t k = 0; k <= 16 && k < ins.size(); ++k) {
				if (l == ins[ins.size() - 1 - k]) {
					++heldRaw;
					break;
				}
			}
		}
	};
	int whole = 0, quantised = 0, heldRaw = 0;
	run(0.0f, whole, quantised, heldRaw);
	CHECK(whole > 200);
	CHECK(quantised == whole);
	run(1.0f, whole, quantised, heldRaw);
	CHECK(whole > 200);
	CHECK(heldRaw == whole);
	CHECK(quantised < whole / 4);
}

TEST_CASE("Pinwheel's Repeat: each petal's first slice is the sound itself, then it loops, every slice again to the sample") {
	pw::Settings s = base();
	s.breeze = 0.2f;
	rot(s, 0).topRate = 1.0f;
	only(s, pw::Effect::Repeat, 1.0f);
	rot(s, 0).edge = 1.0f;
	rot(s, 0).width = 0.9f;
	auto e = made(s);
	const double step = 1.0e-4;
	const int seam = static_cast<int>(std::lround(pw::kRepeatSeamSeconds * kSampleRate));
	int firstExact = 0, firstAll = 0, loopExact = 0, loopAll = 0;
	int tSince = -1;
	int startWas = -1;
	float prev = 0.0f;
	std::vector<double> rollHist;
	double worstMix = 0.0;
	for (int n = 0; n < 6 * 48000; ++n) {
		float l = static_cast<float>(step * (n % 20000));
		float r = l;
		const float in = l;
		if (n % kTick == 0) {
			e->tick();
		}
		e->processStereo(&l, &r, 1);
		const double shape = e->lastShapeForTest(0);
		const int startNow = e->repeatForTest().startForTest();
		tSince = shape > 0.0 ? ((prev == 0.0f || startNow != startWas) ? 0 : tSince + 1) : -1;
		startWas = startNow;
		prev = static_cast<float>(shape);
		const double roll = e->repeatForTest().lastRollForTest();
		rollHist.push_back(roll);
		if (shape > 0.0) {
			worstMix = std::max(worstMix, std::fabs(static_cast<double>(l) - (in + shape * (roll - in))));
		}
		if (shape <= 0.0 || tSince < 0 || n < 48000) {
			continue;
		}
		const int slice = e->repeatForTest().sliceForTest();
		if (tSince < slice) {
			++firstAll;
			firstExact += roll == static_cast<double>(in) ? 1 : 0;
		}
		else if (tSince % slice >= seam) {
			++loopAll;
			loopExact += std::fabs(roll - rollHist[rollHist.size() - 1 - static_cast<size_t>(slice)]) < 1e-6 ? 1 : 0;
		}
	}
	CHECK(firstAll > 1000);
	CHECK(firstExact == firstAll);
	CHECK(loopAll > 1000);
	CHECK(loopExact == loopAll);
	CHECK(worstMix < 1e-6);
}

TEST_CASE("Pinwheel's Repeat never loops one slice for ever: braked to a stop mid-petal, the slice is never older than half its line") {
	pw::Settings s = base();
	s.breeze = 0.6f;
	only(s, pw::Effect::Repeat, 1.0f);
	rot(s, 0).width = 1.0f;
	rot(s, 0).petals = 1;
	auto e = made(s);
	std::vector<float> l(48000);
	uint32_t x = 7u;
	for (float& v : l) {
		x = x * 1664525u + 1013904223u;
		v = static_cast<float>((static_cast<double>(x >> 8) / 16777216.0 * 2.0 - 1.0) * 0.5);
	}
	std::vector<float> r = l;
	runTicked(*e, l, r);
	s.brake = true;
	e->setTarget(s);
	std::vector<float> more(l.begin(), l.begin() + 24000);
	std::vector<float> moreR = more;
	runTicked(*e, more, moreR);
	REQUIRE(e->rotorForTest(0).s == 0.0);
	int worstAge = 0;
	for (int block = 0; block < 2 * 48000 / kTick; ++block) {
		std::vector<float> bl(l.begin() + (block * kTick) % 40000, l.begin() + (block * kTick) % 40000 + kTick);
		std::vector<float> br = bl;
		e->tick();
		e->processStereo(bl.data(), br.data(), kTick);
		const pw::RepeatDoes& rd = e->repeatForTest();
		worstAge = std::max(worstAge, (rd.writeForTest() - rd.startForTest()) & (pw::kRepeatLine - 1));
	}
	REQUIRE(e->repeatForTest().covering());
	CHECK(worstAge <= pw::kRepeatHold + kTick);
}

TEST_CASE("Pinwheel's Air breathes once on every petal's leading edge, every rotor on, and not at all over silence") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	s.air = 1.0f;
	only(s, pw::Effect::Gate, 0.0f);
	rot(s, 1).on = true;
	rot(s, 1).ratio = 4; // 2
	auto e = made(s);
	auto w1 = made(s);
	auto w2 = made(s);
	const Ticked t1 = runWindowed(*w1, pw::Out::Rotor1, 1500, 0.0f, 0.0f);
	const Ticked t2 = runWindowed(*w2, pw::Out::Rotor2, 1500, 0.0f, 0.0f);
	std::vector<float> l(1500 * kTick);
	for (size_t i = 0; i < l.size(); ++i) {
		l[i] = static_cast<float>(0.3 * std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / kSampleRate));
	}
	std::vector<float> r = l;
	runTicked(*e, l, r);
	CHECK(static_cast<int>(e->breathsForTest()) == leadingEdges(t1.window) + leadingEdges(t2.window));
	auto quiet = made(s);
	std::vector<float> zl(48000, 0.0f);
	std::vector<float> zr = zl;
	runTicked(*quiet, zl, zr);
	CHECK(std::all_of(zl.begin(), zl.end(), [](float v) { return v == 0.0f; }));
	CHECK(quiet->breathsForTest() > 0);
}

TEST_CASE("Pinwheel with every rotor off, no Doppler and no Air is the sound itself, to the bit, and publishes closed windows") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	rot(s, 0).on = false;
	auto e = made(s);
	std::vector<float> in(48000);
	for (size_t i = 0; i < in.size(); ++i) {
		in[i] = static_cast<float>(0.4 * std::sin(2.0 * kPi * 330.0 * static_cast<double>(i) / kSampleRate));
	}
	std::vector<float> l = in;
	std::vector<float> r = in;
	runTicked(*e, l, r);
	CHECK(l == in);
	CHECK(r == in);
	std::array<float, kTick> w {};
	for (int k = 0; k < 50; ++k) {
		e->tick();
		REQUIRE(e->renderWindow(static_cast<size_t>(pw::Out::Rotor1), w.data()));
		CHECK(std::all_of(w.begin(), w.end(), [](float v) { return v == 0.0f; }));
		std::vector<float> bl(kTick, 0.0f);
		std::vector<float> br = bl;
		e->processStereo(bl.data(), br.data(), kTick);
	}
}

TEST_CASE("Pinwheel's scope: each rotor's points are its published window over the last bar, peak-decimated, oldest first") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	rot(s, 1).on = true;
	rot(s, 1).ratio = 2; // 1/2
	auto e = made(s);
	Capture cap;
	e->setReadingsSink(device::ReadingsSink { &cap, &Capture::publish });
	const int d = pw::scopeDecimationOf(0.5, kSampleRate);
	REQUIRE(d == 2000);
	std::array<std::vector<float>, 3> published;
	std::array<float, kTick> w {};
	const int blocks = 3 * 48000 / kTick;
	for (int b = 0; b < blocks; ++b) {
		e->tick();
		for (int k = 0; k < 3; ++k) {
			REQUIRE(e->renderWindow(static_cast<size_t>(pw::Out::Rotor1) + static_cast<size_t>(k), w.data()));
			published[static_cast<size_t>(k)].insert(published[static_cast<size_t>(k)].end(), w.begin(), w.end());
		}
		std::vector<float> l(kTick, 0.0f);
		std::vector<float> r = l;
		e->processStereo(l.data(), r.data(), kTick);
	}
	const int groups = static_cast<int>(published[0].size()) / d;
	REQUIRE(groups >= static_cast<int>(pw::kScopePoints));
	for (int k = 0; k < 3; ++k) {
		CAPTURE(k);
		for (size_t i = 0; i < pw::kScopePoints; ++i) {
			const int g = groups - static_cast<int>(pw::kScopePoints) + static_cast<int>(i);
			const auto& p = published[static_cast<size_t>(k)];
			const float want = *std::max_element(p.begin() + g * d, p.begin() + (g + 1) * d);
			CHECK(cap.values[pw::scopeReading(k, i)] == want);
		}
	}
	// THE OFF ROTOR's TRACE IS CLOSED; THE ON ONES' NOT.
	float on1 = 0.0f, on2 = 0.0f, off3 = 0.0f;
	for (size_t i = 0; i < pw::kScopePoints; ++i) {
		on1 = std::max(on1, cap.values[pw::scopeReading(0, i)]);
		on2 = std::max(on2, cap.values[pw::scopeReading(1, i)]);
		off3 = std::max(off3, cap.values[pw::scopeReading(2, i)]);
	}
	CHECK(on1 > 0.9f);
	CHECK(on2 > 0.9f);
	CHECK(off3 == 0.0f);
}

TEST_CASE("Pinwheel's Doppler delays both ears by Doppler x kDopplerSeconds x (1 - cos(2 pi turn)) / 2") {
	pw::Settings s = base();
	s.breeze = 0.6f;
	s.doppler = 1.0f;
	rot(s, 0).on = false;
	auto e = made(s);
	double worst = 0.0;
	double deepest = 0.0;
	const double step = 1.0e-4;
	for (int n = 0; n < 96000; ++n) {
		float l = static_cast<float>(step * n);
		float r = l;
		if (n % kTick == 0) {
			e->tick();
		}
		e->processStereo(&l, &r, 1);
		if (n > 48000) {
			const double measured = static_cast<double>(n) - static_cast<double>(l) / step;
			const double want = pw::kDopplerSeconds * kSampleRate * 0.5 * (1.0 - std::cos(2.0 * kPi * e->lastTurnForTest()));
			worst = std::max(worst, std::fabs(measured - want));
			deepest = std::max(deepest, measured);
		}
	}
	CHECK(worst < 0.1);
	CHECK(deepest > 0.9 * pw::kDopplerSeconds * kSampleRate);
}

TEST_CASE("Pinwheel's feeds: every hit, every note is one gust; Track moves a rotor's Top with the note") {
	SUBCASE("hits") {
		pw::Settings s = base();
		s.feedHits = true;
		auto e = made(s);
		std::vector<float> l(static_cast<size_t>(kSampleRate * 2), 0.0f);
		for (int k = 0; k < 6; ++k) {
			const size_t at = static_cast<size_t>(k) * 12000 + 1000;
			for (size_t i = 0; i < 200; ++i) {
				l[at + i] = static_cast<float>(0.8 * std::exp(-static_cast<double>(i) / 40.0));
			}
		}
		std::vector<float> r = l;
		runTicked(*e, l, r);
		CHECK(e->hitsForTest() == 6);
		CHECK(e->gustsForTest() == 6);
		CHECK(e->rotorForTest(0).s > 0.0);
	}
	SUBCASE("notes and Track") {
		pw::Settings s = base();
		s.feedNotes = true;
		rot(s, 0).track = true;
		rot(s, 0).topRate = 2.0f; // 8 Hz at 120 BPM
		auto e = made(s);
		Capture cap;
		e->setReadingsSink(device::ReadingsSink { &cap, &Capture::publish });
		device::NoteEvent on {};
		on.kind = device::NoteEvent::Kind::On;
		on.key = 72;
		on.velocity = 0.8;
		on.timeSamples = 10;
		e->queueNotes(&on, 1);
		std::vector<float> l(kTick, 0.0f);
		std::vector<float> r = l;
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
		CHECK(e->gustsForTest() == 1);
		REQUIRE(cap.values.size() == static_cast<size_t>(pw::Reading::kCount));
		CHECK(cap.values[pw::rotorReading(0, pw::RotorReading::TopHz)] == doctest::Approx(16.0));
	}
}

TEST_CASE("Pinwheel's mono road is the stereo road's left, to the bit") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	s.doppler = 0.5f;
	s.air = 0.5f;
	eff(s, pw::Effect::Filter).route[0] = true;
	eff(s, pw::Effect::Filter).v[pw::set::kType] = static_cast<float>(pw::FilterType::LP);
	eff(s, pw::Effect::Pan).route[1] = true;
	eff(s, pw::Effect::Repeat).route[2] = true;
	rot(s, 1).on = true;
	rot(s, 2).on = true;
	auto a = made(s);
	auto b = made(s);
	std::vector<float> in(48000);
	for (size_t i = 0; i < in.size(); ++i) {
		in[i] = static_cast<float>(0.4 * std::sin(2.0 * kPi * 330.0 * static_cast<double>(i) / kSampleRate));
	}
	std::vector<float> l = in;
	std::vector<float> r = in;
	std::vector<float> m = in;
	for (size_t i = 0; i < in.size(); i += kTick) {
		a->tick();
		b->tick();
		a->processStereo(l.data() + i, r.data() + i, kTick);
		b->processMono(m.data() + i, kTick);
	}
	CHECK(std::memcmp(l.data(), m.data(), l.size() * sizeof(float)) == 0);
	CHECK(l != in);
}

TEST_CASE("Pinwheel's tail: when the sound stops the output reaches exact silence, the rotors still turning and the device awake while the Breeze turns them") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	s.doppler = 0.6f;
	s.air = 1.0f;
	s.hpWet = 7.0f;
	s.subThru = true;
	for (pw::EffectSettings& x : s.effects) {
		x.route = { true, true, true };
		x.depth = 0.8f;
	}
	eff(s, pw::Effect::Filter).v[pw::set::kReso] = 1.0f;
	eff(s, pw::Effect::Filter).v[pw::set::kType] = static_cast<float>(pw::FilterType::BP);
	rot(s, 1).on = true;
	rot(s, 2).on = true;
	rot(s, 2).clutch = 0.0f;
	auto e = made(s);
	std::vector<float> l(static_cast<size_t>(kSampleRate * 4), 0.0f);
	uint32_t x = 99u;
	for (size_t i = 0; i < static_cast<size_t>(kSampleRate); ++i) {
		x = x * 1664525u + 1013904223u;
		l[i] = static_cast<float>((static_cast<double>(x >> 8) / 16777216.0 * 2.0 - 1.0) * 0.5);
	}
	std::vector<float> r = l;
	runTicked(*e, l, r);
	size_t last = 0;
	for (size_t i = 0; i < l.size(); ++i) {
		if (l[i] != 0.0f || r[i] != 0.0f) {
			last = i;
		}
	}
	CHECK(last > static_cast<size_t>(kSampleRate));
	CHECK(last < static_cast<size_t>(kSampleRate * 2.0));
	CHECK(e->rotorForTest(0).s > 0.0);
	// AND IT STAYS AWAKE WHILE THE BREEZE CAN TURN THE ROTORS (the picture and the outputs carry the motion on silence);
	// with nothing to turn them it rests: see the Clock-on-silence case.
	CHECK(e->canTurn());
	CHECK(e->holdsTail());
}

TEST_CASE("Pinwheel without a tick advances its own rotors, and with one never computes a sample twice") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	auto e = made(s);
	std::vector<float> l(1000, 0.25f);
	std::vector<float> r = l;
	e->processStereo(l.data(), r.data(), 1000);
	CHECK(e->rotorForTest(0).s > 0.0);
	CHECK(e->advancedForTest() == 1000 + static_cast<uint64_t>(e->pendingForTest()));
	for (int k = 0; k < 100; ++k) {
		e->tick();
		std::vector<float> bl(kTick, 0.25f);
		std::vector<float> br = bl;
		e->processStereo(bl.data(), br.data(), kTick);
	}
	CHECK(e->advancedForTest() == 1000 + 100 * kTick + static_cast<uint64_t>(e->pendingForTest()));
	CHECK(e->pendingForTest() == 0);
}

TEST_CASE("Pinwheel's Top is on the grid: 1/16 plays 4 turns a beat at the song's tempo, and reads 1/16, or Hz with no tempo") {
	pw::Settings s = base();
	rot(s, 0).topRate = 1.6f;
	auto e = made(s);
	Capture cap;
	e->setReadingsSink(device::ReadingsSink { &cap, &Capture::publish });
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.4);
	e->setTransportClock(clock);
	runSilent(*e, 0.01);
	REQUIRE(cap.values.size() == static_cast<size_t>(pw::Reading::kCount));
	CHECK(cap.values[pw::rotorReading(0, pw::RotorReading::TopHz)] == doctest::Approx(4.0 / 0.4));
	CHECK(cap.values[static_cast<size_t>(pw::Reading::HaveTempo)] == 1.0f);
	struct View {
		std::vector<float>* readings;
	} v { &cap.values };
	device::TextView view {};
	view.host = &v;
	view.readingCount = [](const void* h) { return static_cast<const View*>(h)->readings->size(); };
	view.reading = [](const void* h, size_t i) { return (*static_cast<const View*>(h)->readings)[i]; };
	char out[32] = {};
	const auto top = static_cast<size_t>(pw::rotorParam(0, pw::RField::Top));
	REQUIRE(pw::kTextOps.format(top, 1.6, view, out, sizeof out));
	CHECK(std::string(out) == "1/16");
	REQUIRE(pw::kTextOps.format(top, 4.0, view, out, sizeof out));
	CHECK(std::string(out) == "40.0 Hz");
	auto none = made(s);
	Capture cap2;
	none->setReadingsSink(device::ReadingsSink { &cap2, &Capture::publish });
	runSilent(*none, 0.01);
	v.readings = &cap2.values;
	REQUIRE(pw::kTextOps.format(top, 1.6, view, out, sizeof out));
	CHECK(std::string(out) == "8.00 Hz");
	// THE SAME FOR A FREE ROTOR's OWN TOP.
	REQUIRE(pw::kTextOps.format(static_cast<size_t>(pw::rotorParam(2, pw::RField::Top)), 0.0, view, out, sizeof out));
	CHECK(std::string(out) == "2.00 Hz");
}

TEST_CASE("Pinwheel's Drag in time: coastSecondsOf is how long the law takes to run from Top down to a stop") {
	for (const double c : { pw::dragOf(0.0f), pw::dragOf(0.5f), pw::dragOf(1.0f) }) {
		for (const double mass : { 0.125, 0.5, 2.0 }) {
			CAPTURE(c);
			CAPTURE(mass);
			double s = 1.0;
			double t = 0.0;
			const double dt = 1.0e-5 * mass;
			while (s > 0.0) {
				s += pw::freeAccelOf(s, 0.0, c, mass) * dt;
				t += dt;
			}
			CHECK(pw::coastSecondsOf(mass, c) == doctest::Approx(t).epsilon(2e-3));
		}
	}
}

TEST_CASE("every control's row is its own: Pinwheel's keys, by Param, restated") {
	std::vector<std::pair<int, std::string>> keys {
		{ 0, "pinwheel_enabled" }, { 1, "pinwheel_hits" }, { 2, "pinwheel_clock" }, { 3, "pinwheel_notes" },
		{ 4, "pinwheel_rate" }, { 5, "pinwheel_poisson" }, { 6, "pinwheel_trig" }, { 7, "pinwheel_wind" },
		{ 8, "pinwheel_gust" }, { 9, "pinwheel_breeze" }, { 10, "pinwheel_depth" }, { 11, "pinwheel_brake" },
		{ 12, "pinwheel_brake_time" }, { 13, "pinwheel_retrig" }, { 14, "pinwheel_retrig_mode" }, { 15, "pinwheel_phase" },
		{ 16, "pinwheel_crown_on" }, { 17, "pinwheel_crown_num" }, { 18, "pinwheel_crown_den" },
		{ 19, "pinwheel_crown_glide" }, { 20, "pinwheel_crown_depth" },
	};
	int at = 21;
	const char* body[] = { "mass", "drag", "top", "track", "drive", "governor", "steps", "petals", "width", "outline",
		                   "sym", "sym_width", "sym_edge", "sym_phase", "sym_asym", "sym_twist", "spread" };
	for (int k = 0; k < 3; ++k) {
		const std::string r = "pinwheel_r" + std::to_string(k + 1) + "_";
		keys.push_back({ at++, r + "on" });
		if (k > 0) {
			keys.push_back({ at++, r + "clutch" });
			keys.push_back({ at++, r + "ratio" });
		}
		for (const char* b : body) {
			keys.push_back({ at++, r + b });
		}
	}
	const std::pair<const char*, int> fx[] = { { "repeat", 5 }, { "crush", 5 }, { "filter", 6 }, { "gate", 5 }, { "pan", 4 } };
	const char* depths[] = { "depth", "depth", "octaves", "depth", "depth" };
	const char* settings[][7] = { { "slice", "decay", "pitch", "reverse", "stutter", "", "" },
		                          { "balance", "jitter", "tone", "fold", "mix", "", "" },
		                          { "type", "freq", "reso", "drive", "key", "slope", "" },
		                          { "invert", "smooth", "duck", "hold", "shape", "", "" },
		                          { "spread", "width", "mode", "haas", "", "", "" } };
	for (int e = 0; e < 5; ++e) {
		const std::string f = std::string("pinwheel_") + fx[e].first + "_";
		keys.push_back({ at++, f + depths[e] });
		for (int i = 0; i < fx[e].second; ++i) {
			keys.push_back({ at++, f + settings[e][i] });
		}
		for (int k = 1; k <= 3; ++k) {
			keys.push_back({ at++, f + "r" + std::to_string(k) });
		}
	}
	for (const char* g : { "doppler", "air", "hp_wet", "sub_thru", "mix", "dub", "seed" }) {
		keys.push_back({ at++, std::string("pinwheel_") + g });
	}
	REQUIRE(keys.size() == static_cast<size_t>(pw::Param::kCount));
	for (const auto& [p, key] : keys) {
		CHECK(std::string(pw::kParamDescs[static_cast<size_t>(p)].key) == key);
	}
	// THE DEFAULTS: rotor 1 on, routed to Gate alone; 2 and 3 off and Geared; four petals each; Top at 1/4.
	const pw::Settings d;
	CHECK(d.rotors[0].on);
	CHECK_FALSE(d.rotors[1].on);
	CHECK_FALSE(d.rotors[2].on);
	CHECK(d.rotors[1].clutch == 1.0f);
	for (const pw::RotorSettings& r : d.rotors) {
		CHECK(r.petals == 4);
		CHECK(pw::topRateOf(r.topRate) == 0.0);
	}
	for (int e = 0; e < pw::kEffects; ++e) {
		const bool gate = e == static_cast<int>(pw::Effect::Gate);
		CHECK(d.effects[static_cast<size_t>(e)].route == std::array<bool, 3> { gate, false, false });
	}
	pw::State st;
	st.settings.feedNotes = true;
	st.settings.rate = 15;
	st.settings.depth = 0.4f;
	st.settings.brakeTime = -1.5f;
	st.settings.retrig = true;
	st.settings.phase = 0.6f;
	st.settings.crownOn = true;
	st.settings.crownNum = 3;
	st.settings.crownDen = 2;
	st.settings.crownDepth = 0.25f;
	st.settings.rotors[1].track = 2;
	st.settings.rotors[2].on = true;
	st.settings.rotors[2].clutch = 0.3f;
	st.settings.rotors[2].mass = 1.5f;
	st.settings.rotors[1].petals = 7;
	st.settings.rotors[1].symZone = 3;
	st.settings.rotors[1].sym[3] = 2.5f;
	st.settings.rotors[0].drive = true;
	st.settings.effects[2].route = { false, true, true };
	st.settings.effects[2].v[pw::set::kReso] = 0.8f;
	st.settings.effects[2].v[pw::set::kType] = 2.0f;
	st.settings.effects[2].v[pw::set::kHz] = 11.0f;
	st.settings.dub = true;
	st.settings.seed = 42;
	const pw::Row row = pw::rowOf(st);
	CHECK(pw::stateOf(row, row.size()) == st);
}

TEST_CASE("Pinwheel's Repeat Stutter: each repeat (1 - Stutter / 2) times as long as the one before, reading the slice's own start") {
	const int slice = 1000;
	const int seam = static_cast<int>(std::lround(pw::kRepeatSeamSeconds * kSampleRate));
	const auto x = [](int n) { return static_cast<double>(static_cast<float>(1.0e-4 * n)); };
	// THE LENGTHS, RESTATED: S_k = max(min(S, 2 seams), round(S r^k)), r = 1 - s / 2; the live pass the slice itself.
	const auto lengthOf = [&](int k, double s) {
		return k == 0 ? slice : std::max(std::min(slice, 2 * seam), static_cast<int>(std::lround(slice * std::pow(1.0 - 0.5 * s, k))));
	};
	for (const double s : { 0.5, 1.0 }) {
		CAPTURE(s);
		auto rd = std::make_unique<pw::RepeatDoes>();
		int k = 0, at = 0;
		double worst = 0.0;
		bool loopsRight = true;
		for (int n = 0; n < 6 * slice; ++n) {
			double l = 1.0e-4 * n;
			double r = l;
			rd->process(l, r, 1.0, slice, 1.0, kSampleRate, 0.0f, 0.0f, false, static_cast<float>(s));
			while (n - at >= lengthOf(k, s)) {
				at += lengthOf(k, s);
				++k;
			}
			loopsRight = loopsRight && rd->lastLoop == k;
			const int i = n - at;
			if (k == 0 || i >= seam) {
				worst = std::max(worst, std::fabs(rd->lastRollForTest() - x(i))); // the slice's own i-th sample
			}
		}
		CHECK(loopsRight);
		CHECK(worst < 1e-12);
		CHECK(k > 6); // shorter and shorter: more loops than the plain roll's five
	}
	CHECK(pw::stutterSliceOf(1000, 0, 1.0f, 72) == 1000);  // the live pass whole
	CHECK(pw::stutterSliceOf(1000, 3, 0.0f, 72) == 1000);  // 0: every repeat the slice
	CHECK(pw::stutterSliceOf(1000, 1, 0.5f, 72) == 750);
	CHECK(pw::stutterSliceOf(1000, 2, 0.5f, 72) == 563);   // round(562.5)
	CHECK(pw::stutterSliceOf(1000, 20, 1.0f, 72) == 144);  // floored at two seams
}

TEST_CASE("Pinwheel's Crush Fold folds the driven sound back into +-1 before the bits; Mix is clean + Mix x (crushed - clean)") {
	CHECK(pw::foldOf(0.5) == doctest::Approx(0.5).epsilon(1e-15)); // the identity inside +-1
	CHECK(pw::foldOf(-0.8) == doctest::Approx(-0.8).epsilon(1e-15));
	CHECK(pw::foldOf(1.5) == doctest::Approx(0.5).epsilon(1e-15)); // folded back
	CHECK(pw::foldOf(2.5) == doctest::Approx(-0.5).epsilon(1e-15));
	CHECK(pw::foldOf(-1.5) == doctest::Approx(-0.5).epsilon(1e-15));
	// FOLD: the crush of x with Fold f is the crush, unfolded, of foldOf((1 + kFoldGain f a) x), to the bit.
	for (const double shape : { 0.3, 1.0 }) {
		CAPTURE(shape);
		pw::CrushDoes folded, plain;
		double worst = 0.0;
		const double a = 0.8 * shape;
		for (int n = 0; n < 2000; ++n) {
			const double v = 0.6 * std::sin(0.01 * n);
			double l = v, r = -v;
			folded.process(l, r, shape, 0.8, 0.5f, 0.0f, 1.0f, kSampleRate, 0.75f, 1.0f);
			const double g = 1.0 + pw::kFoldGain * 0.75 * a;
			double pl = pw::foldOf(g * v), pr = pw::foldOf(-g * v);
			plain.process(pl, pr, shape, 0.8, 0.5f, 0.0f, 1.0f, kSampleRate, 0.0f, 1.0f);
			worst = std::max({ worst, std::fabs(l - pl), std::fabs(r - pr) });
		}
		CHECK(worst == 0.0);
	}
	// MIX: m of the crushed beside 1 - m of the clean.
	pw::CrushDoes mixed, whole;
	double worst = 0.0;
	for (int n = 0; n < 2000; ++n) {
		const double v = 0.6 * std::sin(0.01 * n);
		double l = v, r = 0.5 * v;
		mixed.process(l, r, 1.0, 1.0, 0.3f, 0.0f, 1.0f, kSampleRate, 0.0f, 0.25f);
		double wl = v, wr = 0.5 * v;
		whole.process(wl, wr, 1.0, 1.0, 0.3f, 0.0f, 1.0f, kSampleRate, 0.0f, 1.0f);
		worst = std::max({ worst, std::fabs(l - (v + 0.25 * (wl - v))), std::fabs(r - (0.5 * v + 0.25 * (wr - 0.5 * v))) });
	}
	CHECK(worst < 1e-15);
}

TEST_CASE("Pinwheel's Filter Slope 24 is two stages of its type, Butterworth then Reso") {
	// THE TWO STAGES, RESTATED (TPT SVF), against FilterDoes at 24.
	struct S { double ic1 = 0.0, ic2 = 0.0; };
	const auto step = [](S& f, double x, double g, double k, int type) {
		const double a1 = 1.0 / (1.0 + g * (g + k)), a2 = g * a1, a3 = g * a2;
		const double v3 = x - f.ic2, v1 = a1 * f.ic1 + a2 * v3, v2 = f.ic2 + a2 * f.ic1 + a3 * v3;
		f.ic1 = 2.0 * v1 - f.ic1;
		f.ic2 = 2.0 * v2 - f.ic2;
		return type == 3 ? x - k * v1 - v2 : (type == 2 ? k * v1 : v2);
	};
	for (const int type : { 1, 2, 3 }) {
		CAPTURE(type);
		pw::FilterDoes f;
		S a, b;
		const double hz = 800.0;
		const double g = std::tan(kPi * hz / kSampleRate);
		const double k = pw::shadeDampingOf(0.4f);
		double worst = 0.0;
		for (int n = 0; n < 4000; ++n) {
			const double v = 0.5 * std::sin(0.05 * n) + 0.2 * std::sin(0.7 * n);
			double l = v, r = v;
			f.process(l, r, 0.0, static_cast<pw::FilterType>(type), hz, 0.4f, kSampleRate, 0.0f, true);
			const double want = step(b, step(a, v, g, std::sqrt(2.0), type), g, k, type);
			worst = std::max(worst, std::fabs(l - want));
		}
		CHECK(worst < 1e-9);
	}
	// STEEPER: a lowpass at 500 Hz passes 4 kHz (three octaves up) at about -36 dB at 12, about -72 at 24.
	const auto gainAt = [](bool steep) {
		pw::FilterDoes f;
		double peak = 0.0;
		for (int n = 0; n < 48000; ++n) {
			double l = std::sin(2.0 * kPi * 4000.0 * n / kSampleRate), r = l;
			f.process(l, r, 0.0, pw::FilterType::LP, 500.0, 0.0f, kSampleRate, 0.0f, steep);
			if (n > 24000) peak = std::max(peak, std::fabs(l));
		}
		return 20.0 * std::log10(peak);
	};
	const double g12 = gainAt(false), g24 = gainAt(true);
	CAPTURE(g12);
	CAPTURE(g24);
	CHECK(g12 < -30.0);
	CHECK(g12 > -42.0);
	CHECK(g24 < -60.0);
}

TEST_CASE("Pinwheel's Gate Hold keeps the dip at its deepest Hold x 100 ms, then lets go over the floor; Shape raises the drive to 2^(-2 Shape)") {
	// SHAPE, by value: gain 1 - Depth x window^(2^(-2c)).
	for (const float c : { -1.0f, -0.5f, 0.5f, 1.0f }) {
		CAPTURE(c);
		for (const double w : { 0.1, 0.25, 0.7 }) {
			pw::GateDoes g;
			double l = 1.0, r = 1.0;
			g.process(l, r, w, 0.8, false, 0.0f, 0.0f, 0.0, kSampleRate, 0.0f, c);
			CHECK(l == doctest::Approx(1.0 - 0.8 * std::pow(w, std::exp2(-2.0 * c))).epsilon(1e-14));
		}
	}
	CHECK(pw::gateShapedOf(0.25, 0.5f) == doctest::Approx(0.5).epsilon(1e-15)); // up fuller
	CHECK(pw::gateShapedOf(0.5, -0.5f) == doctest::Approx(0.25).epsilon(1e-15)); // down narrower
	// HOLD 0.5: a dip to silence over samples 0..99 is held at silence for 50 ms more, then lifts no faster than a
	// whole dip in kMinEdgeSeconds, and is the gate's own again.
	const int holdFor = static_cast<int>(std::lround(0.5 * pw::kGateHoldSeconds * kSampleRate));
	const double rise = 1.0 / (pw::kMinEdgeSeconds * kSampleRate);
	pw::GateDoes g;
	bool held = true, risesRight = true;
	double gain = 0.0;
	for (int n = 0; n < 100 + holdFor + 100; ++n) {
		double l = 1.0, r = 1.0;
		g.process(l, r, n < 100 ? 1.0 : 0.0, 1.0, false, 0.0f, 0.0f, 0.0, kSampleRate, 0.5f, 0.0f);
		if (n < 100 + holdFor) {
			held = held && l == 0.0;
		}
		else {
			const double want = std::min(1.0, (n - 100 - holdFor + 1) * rise);
			risesRight = risesRight && std::fabs(l - want) < 1e-12;
		}
		gain = l;
	}
	CHECK(held);
	CHECK(risesRight);
	CHECK(gain == 1.0);
}

TEST_CASE("Pinwheel's Pan Sweep carries the sound across each petal, leading side to trailing, by its position across; Haas delays the far ear") {
	// THE POSITION ACROSS, from the ring: 0 at a petal's leading side, a half at its centre, 1 at its trailing side.
	std::array<pw::Petal, pw::kPetalsMax> ps {};
	ps[0] = pw::Petal { 0.5, 0.6, 0.0f, 0.0 };
	CHECK(pw::ringReadOf(0.2 + 1.0e-6, 1, ps, 1.0).across == doctest::Approx(0.0).epsilon(1e-5));
	CHECK(pw::ringReadOf(0.35, 1, ps, 1.0).across == doctest::Approx(0.25).epsilon(1e-12));
	CHECK(pw::ringReadOf(0.5, 1, ps, 1.0).across == doctest::Approx(0.5).epsilon(1e-12));
	CHECK(pw::ringReadOf(0.65, 1, ps, 1.0).across == doctest::Approx(0.75).epsilon(1e-12));
	CHECK(pw::ringReadOf(0.65, 1, ps, 1.0).window == pw::ringWindowOf(0.65, 1, ps, 1.0));
	// THE THROW, by value: Depth x Spread x (2a - 1) x sqrt(window).
	CHECK(pw::sweepThrowOf(0.0, 0.25, 0.8, 0.5f) == doctest::Approx(-0.2).epsilon(1e-15));
	CHECK(pw::sweepThrowOf(1.0, 1.0, 0.8, 0.5f) == doctest::Approx(0.4).epsilon(1e-15));
	CHECK(pw::sweepThrowOf(0.5, 1.0, 0.8, 0.5f) == 0.0);
	// THE ENGINE: under each petal the throw is the sweep's at that sample's own position and window.
	pw::Settings s = base();
	s.breeze = 0.5f;
	only(s, pw::Effect::Pan, 1.0f);
	eff(s, pw::Effect::Pan).v[pw::set::kSpread] = 1.0f;
	eff(s, pw::Effect::Pan).v[pw::set::kMode] = 1.0f;
	auto e = made(s);
	double worst = 0.0;
	int early = 0, late = 0;
	for (int n = 0; n < 48000; ++n) {
		float l = 0.5f, r = 0.5f;
		if (n % kTick == 0) e->tick();
		e->processStereo(&l, &r, 1);
		const double w = e->lastDriveForTest(pw::Effect::Pan);
		const double a = e->lastAcrossForTest(0);
		const double want = pw::sweepThrowOf(a, w, 1.0, 1.0f);
		worst = std::max(worst, std::fabs(e->panForTest().lastThrow - want));
		if (w > 0.3) {
			early += a < 0.3 && l > r ? 1 : 0; // the leading side: left
			late += a > 0.7 && r > l ? 1 : 0;  // the trailing side: right
		}
	}
	CHECK(worst < 1e-12);
	CHECK(early > 100);
	CHECK(late > 100);
	// HAAS: no throw (Spread 0); the first pass flips the side to the left, so the far ear is the right: after the glide
	// it is the input D = Haas x 20 ms ago, the near ear untouched.
	auto p = std::make_unique<pw::PanDoes>();
	const double d = 0.25 * pw::kHaasSeconds * kSampleRate; // 240 samples
	double nearWorst = 0.0, farWorst = 0.0;
	for (int n = 0; n < 60000; ++n) {
		double l = 1.0e-5 * n, r = l;
		p->process(l, r, 1.0, 1.0, 0.0f, 0.0f, false, 0.5, 0.25f, kSampleRate);
		if (n > 48000) {
			nearWorst = std::max(nearWorst, std::fabs(l - 1.0e-5 * n));
			farWorst = std::max(farWorst, std::fabs(r - 1.0e-5 * (n - d)));
		}
	}
	CHECK(nearWorst == 0.0);
	CHECK(farWorst < 2e-6); // float storage of the line
	CHECK(p->delay == doctest::Approx(d).epsilon(1e-6));
	// LEVEL UNCHANGED: a sine's far ear at full Haas has the near ear's level.
	auto q = std::make_unique<pw::PanDoes>();
	double peakL = 0.0, peakR = 0.0;
	for (int n = 0; n < 60000; ++n) {
		double l = 0.5 * std::sin(0.03 * n), r = l;
		q->process(l, r, 1.0, 1.0, 0.0f, 0.0f, false, 0.5, 1.0f, kSampleRate);
		if (n > 48000) {
			peakL = std::max(peakL, std::fabs(l));
			peakR = std::max(peakR, std::fabs(r));
		}
	}
	CHECK(peakR == doctest::Approx(peakL).epsilon(2e-3));
}

TEST_CASE("Pinwheel's filled-out settings start where they change nothing: each default the value its effect ignores") {
	const auto def = [](pw::Effect e, size_t n) { return pw::effectDefaults(e).v[n]; };
	CHECK(def(pw::Effect::Repeat, pw::set::kStutter) == 0.0f);
	CHECK(def(pw::Effect::Crush, pw::set::kFold) == 0.0f);
	CHECK(def(pw::Effect::Crush, pw::set::kMix) == 1.0f);
	CHECK(def(pw::Effect::Filter, pw::set::kSlope) == 0.0f);
	CHECK(def(pw::Effect::Gate, pw::set::kHold) == 0.0f);
	CHECK(def(pw::Effect::Gate, pw::set::kShape) == 0.0f);
	CHECK(def(pw::Effect::Pan, pw::set::kMode) == 0.0f);
	CHECK(def(pw::Effect::Pan, pw::set::kHaas) == 0.0f);
	// AND AT THOSE VALUES EACH UNIT IS ITS OLD SELF, to the bit: the call with them is the call without them.
	pw::CrushDoes c1, c2;
	pw::GateDoes g1, g2;
	auto p1 = std::make_unique<pw::PanDoes>();
	auto p2 = std::make_unique<pw::PanDoes>();
	pw::FilterDoes f1, f2;
	bool same = true;
	for (int n = 0; n < 4000; ++n) {
		const double v = 0.6 * std::sin(0.013 * n), w = 0.5 + 0.5 * std::sin(0.002 * n);
		double a = v, b = -v, c = v, d = -v;
		c1.process(a, b, w, 0.8, 0.4f, 0.0f, 0.7f, kSampleRate);
		c2.process(c, d, w, 0.8, 0.4f, 0.0f, 0.7f, kSampleRate, def(pw::Effect::Crush, pw::set::kFold), def(pw::Effect::Crush, pw::set::kMix));
		same = same && a == c && b == d;
		g1.process(a, b, w, 0.7, false, 0.3f, 0.2f, 0.5, kSampleRate);
		g2.process(c, d, w, 0.7, false, 0.3f, 0.2f, 0.5, kSampleRate, def(pw::Effect::Gate, pw::set::kHold), def(pw::Effect::Gate, pw::set::kShape));
		same = same && a == c && b == d;
		p1->process(a, b, w, 0.7, 0.6f, 0.2f);
		p2->process(c, d, w, 0.7, 0.6f, 0.2f, def(pw::Effect::Pan, pw::set::kMode) >= 0.5f, 0.3, def(pw::Effect::Pan, pw::set::kHaas), kSampleRate);
		same = same && a == c && b == d;
		f1.process(a, b, w, pw::FilterType::LP, 900.0, 0.5f, kSampleRate, 0.2f);
		f2.process(c, d, w, pw::FilterType::LP, 900.0, 0.5f, kSampleRate, 0.2f, def(pw::Effect::Filter, pw::set::kSlope) >= 0.5f);
		same = same && a == c && b == d;
	}
	CHECK(same);
}

TEST_CASE("Pinwheel's Enabled Off is the sound itself, bit for bit, once a 5 ms crossfade has settled; On again fades the chop back; loaded Off it starts as the sound") {
	// TWO ENGINES ON THE SAME SOUND: one stays On (the chop it would make), one is switched Off past the first second (the
	// breeze has spun the rotor up) at the first sample a petal covers, so the fade runs across a chop.
	pw::Settings s = base();
	s.breeze = 0.6f;
	only(s, pw::Effect::Gate, 1.0f);
	auto on = made(s);
	auto off = made(s);
	const int fade = static_cast<int>(std::lround(0.005 * kSampleRate)); // 240 samples
	const auto in = [](int n) { return static_cast<float>(0.4 * std::sin(0.031 * n) + 0.1 * std::sin(0.0021 * n)); };
	int lawWrong = 0, chopped = 0, fadeActed = 0;
	double bRamp = 0.0;
	int offAt = -1;
	bool settledExact = true;
	for (int n = 0; n < 72000; ++n) {
		if (offAt < 0 && n >= 48000 && on->lastShapeForTest(0) > 0.5) {
			offAt = n;
			pw::Settings o = s;
			o.enabled = false;
			off->setTarget(o);
		}
		if (n % kTick == 0) {
			on->tick();
			off->tick();
		}
		float wl = in(n), wr = -in(n), ol = in(n), orr = -in(n);
		on->processStereo(&wl, &wr, 1);
		off->processStereo(&ol, &orr, 1);
		if (offAt < 0) {
			lawWrong += ol != wl ? 1 : 0; // On: the twins are the same engine
			chopped += wl != in(n) ? 1 : 0;
			continue;
		}
		const int k = n - offAt + 1; // the k-th sample of the fade
		if (k < fade) {
			// THE LAW, RESTATED: wet + b (dry - wet), b rising by 1/240 a sample (summed, as a ramp is), in float rounding.
			bRamp = std::min(1.0, bRamp + 1.0 / static_cast<double>(fade));
			const double b = bRamp;
			const float wantL = static_cast<float>(wl + b * (static_cast<double>(in(n)) - wl));
			lawWrong += ol != wantL ? 1 : 0;
			fadeActed += wl != in(n) ? 1 : 0; // the chop is there to fade from
		}
		else {
			settledExact = settledExact && ol == in(n) && orr == -in(n); // the sound itself
		}
	}
	CHECK(chopped > 5000); // not vacuous: On, the gate does chop
	REQUIRE(offAt > 0);
	CHECK(fadeActed > 100);
	CHECK(lawWrong == 0);
	CHECK(settledExact);
	CHECK(off->bypassForTest() == 1.0);
	CHECK_FALSE(off->holdsTail()); // Off, nothing of its own sounds
	// ON AGAIN: the bypass falls back by 1/240 a sample, and the chop returns.
	off->setTarget(s);
	int back = 0;
	double was = off->bypassForTest();
	bool falls = true;
	for (int n = 72000; n < 96000; ++n) {
		if (n % kTick == 0) off->tick();
		float l = in(n), r = -in(n);
		off->processStereo(&l, &r, 1);
		falls = falls && off->bypassForTest() <= was;
		was = off->bypassForTest();
		back += l != in(n) ? 1 : 0;
	}
	CHECK(falls);
	CHECK(off->bypassForTest() == 0.0);
	CHECK(back > 1000);
	// LOADED OFF: the very first sample is the sound itself, no fade from a chop.
	pw::Settings o = s;
	o.enabled = false;
	auto loaded = made(o);
	CHECK(loaded->bypassForTest() == 1.0); // at b = 1 from the start, not fading in from 0
	bool first = true;
	for (int n = 0; n < 4800; ++n) {
		if (n % kTick == 0) loaded->tick();
		float l = in(n), r = -in(n);
		loaded->processStereo(&l, &r, 1);
		first = first && l == in(n) && r == -in(n);
	}
	CHECK(first);
	CHECK_FALSE(loaded->holdsTail());
}

namespace {

/// A STOPPED ROTOR AT A KNOWN PLACE ACROSS ITS ONE PETAL: no wind, no breeze, so rotor 1 rests at Phase, and Phase puts the
/// turn at `across` (0 the petal's leading side .. 1 its trailing). Pan alone on it, in Orbit at full Spread.
pw::Settings orbitAt(double across, float depth) {
	pw::Settings s = base();
	only(s, pw::Effect::Pan, depth);
	rot(s, 0).petals = 1;
	rot(s, 0).width = 0.8f;
	rot(s, 0).edge = 0.0f;
	const double half = 0.5 * pw::petalWidthOf(0.8f);
	s.phase = static_cast<float>(0.5 + (2.0 * across - 1.0) * half);
	eff(s, pw::Effect::Pan).v[pw::set::kSpread] = 1.0f;
	eff(s, pw::Effect::Pan).v[pw::set::kMode] = static_cast<float>(pw::PanMode::Orbit);
	return s;
}

/// THE COMPLEX AMPLITUDE OF A PROBE AT omega IN x[from .. from + n): its in-phase and quadrature parts.
std::complex<double> probeOf(const std::vector<float>& x, size_t from, size_t n, double omega) {
	std::complex<double> acc {};
	for (size_t i = from; i < from + n; ++i) {
		acc += static_cast<double>(x[i]) * std::exp(std::complex<double>(0.0, -omega * static_cast<double>(i)));
	}
	return acc * (2.0 / static_cast<double>(n));
}

} // namespace

TEST_CASE("Pinwheel's Pan Orbit takes the sound round the head: the far ear late by the head's delay, dipped and in its shadow, by value") {
	// THE SIDE, RESTATED: Depth x sqrt(window) x sin(Spread x 2 pi x (a - 1/2)).
	CHECK(pw::orbitSideOf(0.25, 1.0, 1.0, 1.0f) == doctest::Approx(-1.0).epsilon(1e-12)); // a quarter round: left
	CHECK(pw::orbitSideOf(0.75, 1.0, 1.0, 1.0f) == doctest::Approx(1.0).epsilon(1e-12));  // three quarters: right
	CHECK(std::fabs(pw::orbitSideOf(0.5, 1.0, 1.0, 1.0f)) < 1e-15);                       // in front
	CHECK(pw::orbitSideOf(0.75, 0.25, 0.8, 0.5f) == doctest::Approx(0.8 * 0.5 * std::sin(0.5 * kPi * 0.5)).epsilon(1e-12));
	// THE FAR EAR AT A KNOWN AZIMUTH: a 500 Hz probe in both ears, the rotor stopped at three quarters across (the source
	// right of the head, so the far ear is the left), and at a quarter (left, so the far ear is the right).
	const double f = 500.0;
	const double omega = 2.0 * kPi * f / kSampleRate;
	for (const double across : { 0.75, 0.25, 0.65 }) {
		CAPTURE(across);
		auto e = made(orbitAt(across, 1.0f));
		const int total = 48000;
		std::vector<float> L(static_cast<size_t>(total)), R(static_cast<size_t>(total)), X(static_cast<size_t>(total));
		double a = 0.0, w = 0.0;
		bool still = true;
		for (int n = 0; n < total; ++n) {
			const float x = static_cast<float>(0.5 * std::sin(omega * n));
			float l = x, r = x;
			if (n % kTick == 0) e->tick();
			e->processStereo(&l, &r, 1);
			L[static_cast<size_t>(n)] = l;
			R[static_cast<size_t>(n)] = r;
			X[static_cast<size_t>(n)] = x;
			if (n == 1000) {
				a = e->lastAcrossForTest(0);
				w = e->lastShapeForTest(0);
			}
			still = still && (n < 1000 || e->lastAcrossForTest(0) == a);
		}
		REQUIRE(still); // the rotor did not move
		CHECK(a == doctest::Approx(across).epsilon(1e-6));
		const double side = pw::orbitSideOf(a, w, 1.0, 1.0f);
		const double u = std::fabs(side);
		REQUIRE(u > 0.3);
		const bool farLeft = side > 0.0;
		// THE DELAY IN SAMPLES: the head's, at this side.
		CHECK(e->lastOrbitItdForTest() == doctest::Approx(pw::kOrbitItdSeconds * kSampleRate * u).epsilon(1e-12));
		const size_t from = 24000, len = 19200; // a whole number of periods (500 Hz at 48 kHz: 96 samples)
		const std::complex<double> in = probeOf(X, from, len, omega);
		const std::complex<double> nearEar = probeOf(farLeft ? R : L, from, len, omega);
		const std::complex<double> farEar = probeOf(farLeft ? L : R, from, len, omega);
		// THE NEAR EAR IS THE SOUND ITSELF.
		CHECK(std::abs(nearEar / in - 1.0) < 1e-9);
		// THE FAR EAR, RESTATED: (1 - dip u) x e^{-j w D} x ((1 - k u) + k u H(w)), H the one-pole y += c (x - y).
		const double c = 1.0 - std::exp(-2.0 * kPi * pw::kOrbitShadowHz / kSampleRate);
		const std::complex<double> H = c / (1.0 - (1.0 - c) * std::exp(std::complex<double>(0.0, -omega)));
		const double D = pw::kOrbitItdSeconds * kSampleRate * u;
		const std::complex<double> want = (1.0 - pw::kOrbitFarDip * u) * std::exp(std::complex<double>(0.0, -omega * D))
		                                  * ((1.0 - pw::kOrbitShadowShare * u) + pw::kOrbitShadowShare * u * H);
		const std::complex<double> got = farEar / in;
		CAPTURE(std::abs(got));
		CAPTURE(std::abs(want));
		CHECK(std::abs(got) == doctest::Approx(std::abs(want)).epsilon(1e-3));   // the dip and the shadow's gain at 500 Hz
		CHECK(std::arg(got) == doctest::Approx(std::arg(want)).epsilon(1e-3));   // the delay (and the shadow's phase)
		CHECK(std::abs(got) < 0.9);                                                // not vacuous: the far ear is quieter
	}
}

TEST_CASE("Pinwheel's Pan Orbit and Doppler share the line: both ears late by the tips' delay, the far ear later by the head's") {
	const double f = 500.0;
	const double omega = 2.0 * kPi * f / kSampleRate;
	pw::Settings s = orbitAt(0.75, 1.0f);
	s.doppler = 0.5f;
	auto e = made(s);
	std::vector<float> L(48000), R(48000), X(48000);
	double a = 0.0, w = 0.0, turn = 0.0;
	for (int n = 0; n < 48000; ++n) {
		const float x = static_cast<float>(0.5 * std::sin(omega * n));
		float l = x, r = x;
		if (n % kTick == 0) e->tick();
		e->processStereo(&l, &r, 1);
		L[static_cast<size_t>(n)] = l;
		R[static_cast<size_t>(n)] = r;
		X[static_cast<size_t>(n)] = x;
		if (n == 1000) {
			a = e->lastAcrossForTest(0);
			w = e->lastShapeForTest(0);
			turn = e->lastTurnForTest();
		}
	}
	const double side = pw::orbitSideOf(a, w, 1.0, 1.0f);
	REQUIRE(side > 0.3); // the source right: the far ear is the left
	// THE TIPS' DELAY, RESTATED (Doppler x kDopplerSeconds x (1 - cos 2 pi turn) / 2), on both ears; the head's on the far.
	const double dop = 0.5 * pw::kDopplerSeconds * kSampleRate * 0.5 * (1.0 - std::cos(2.0 * kPi * turn));
	REQUIRE(dop > 1.0);
	const std::complex<double> in = probeOf(X, 24000, 19200, omega);
	const std::complex<double> nearEar = probeOf(R, 24000, 19200, omega) / in;
	const std::complex<double> farEar = probeOf(L, 24000, 19200, omega) / in;
	CHECK(std::arg(nearEar) == doctest::Approx(std::arg(std::exp(std::complex<double>(0.0, -omega * dop)))).epsilon(1e-3));
	const double u = std::fabs(side);
	const double c = 1.0 - std::exp(-2.0 * kPi * pw::kOrbitShadowHz / kSampleRate);
	const std::complex<double> H = c / (1.0 - (1.0 - c) * std::exp(std::complex<double>(0.0, -omega)));
	const std::complex<double> want = (1.0 - pw::kOrbitFarDip * u)
	                                  * std::exp(std::complex<double>(0.0, -omega * (dop + pw::kOrbitItdSeconds * kSampleRate * u)))
	                                  * ((1.0 - pw::kOrbitShadowShare * u) + pw::kOrbitShadowShare * u * H);
	CHECK(std::abs(farEar) == doctest::Approx(std::abs(want)).epsilon(2e-3));
	CHECK(std::arg(farEar) == doctest::Approx(std::arg(want)).epsilon(2e-3));
}

TEST_CASE("Pinwheel's Pan Orbit at Depth 0 is the sound itself, bit for bit; brought to 0 from a full orbit, both ears are alike again") {
	auto orbit = made(orbitAt(0.75, 0.0f));
	pw::Settings flip = orbitAt(0.75, 0.0f);
	eff(flip, pw::Effect::Pan).v[pw::set::kMode] = static_cast<float>(pw::PanMode::Flip);
	auto plain = made(flip);
	bool same = true;
	for (int n = 0; n < 9600; ++n) {
		const float x = static_cast<float>(0.4 * std::sin(0.02 * n));
		float a = x, b = x * 0.5f, c = x, d = x * 0.5f;
		if (n % kTick == 0) {
			orbit->tick();
			plain->tick();
		}
		orbit->processStereo(&a, &b, 1);
		plain->processStereo(&c, &d, 1);
		same = same && a == c && b == d && a == x && b == x * 0.5f;
	}
	CHECK(same);
	// FULL, THEN 0: a stale side would keep the far ear late; it is placed by nothing, so both ears of a mono sound agree.
	auto e = made(orbitAt(0.75, 1.0f));
	bool differed = false;
	for (int n = 0; n < 4800; ++n) {
		float l = static_cast<float>(0.4 * std::sin(0.02 * n)), r = l;
		if (n % kTick == 0) e->tick();
		e->processStereo(&l, &r, 1);
		differed = differed || l != r;
	}
	CHECK(differed);
	e->setTarget(orbitAt(0.75, 0.0f));
	bool alike = true;
	for (int n = 4800; n < 9600; ++n) {
		float l = static_cast<float>(0.4 * std::sin(0.02 * n)), r = l;
		if (n % kTick == 0) e->tick();
		e->processStereo(&l, &r, 1);
		alike = alike && l == r;
	}
	CHECK(alike);
}

TEST_CASE("Pinwheel's Pan Orbit's tail reaches exact silence: the head's line and shadow empty out, and the device lets go") {
	pw::Settings s = orbitAt(0.75, 1.0f);
	s.doppler = 0.5f;
	auto e = made(s);
	for (int n = 0; n < 4800; ++n) {
		float l = static_cast<float>(0.5 * std::sin(0.05 * n)), r = l;
		if (n % kTick == 0) e->tick();
		e->processStereo(&l, &r, 1);
	}
	int lastNonZero = -1;
	for (int n = 0; n < 96000; ++n) { // two seconds: the sound's own envelope lets go at about 1.3 s, Flip or Orbit alike
		float l = 0.0f, r = 0.0f;
		if (n % kTick == 0) e->tick();
		e->processStereo(&l, &r, 1);
		if (l != 0.0f || r != 0.0f) {
			lastNonZero = n;
		}
	}
	CHECK(lastNonZero >= 0);     // not vacuous: the far ear's delay and shadow rang on
	CHECK(lastNonZero < 24000);  // and then exactly nothing
	CHECK_FALSE(e->holdsTail()); // and the device lets go
}


namespace {
/// THE INDEX OF A DIVISION BY ITS NAME ("1/4"), from the SDK's own table.
int divisionNamed(const char* name) {
	for (size_t i = 0; i < std::size(device::kDivisionNames); ++i) {
		if (std::string_view(device::kDivisionNames[i]) == name) {
			return static_cast<int>(i);
		}
	}
	FAIL("no division " << name);
	return 0;
}
/// NO SOUND AT ALL, Clock on at 1/4 at 120 BPM (a light every half second), and a Gust: n samples of exact zeros.
struct Silent {
	std::unique_ptr<Engine> e;
	bool silentOut = true;
	std::vector<float> speeds;   // Speed's output at each tick
	std::vector<float> rotor1;   // Rotor 1's output at each tick
	int at = 0; // samples run so far
	explicit Silent(pw::Settings s) : e(made(s)) {}
	/// `samples` more, or until the first gust has reached the rotors when `untilKick`.
	void run(int samples, bool untilKick = false) {
		device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
		clock.playing = true;
		for (int n = 0; n < samples && !(untilKick && e->lastKickForTest() > 0.0); n += kTick, at += kTick) {
			clock.songPositionBeats = static_cast<double>(at) / (0.5 * kSampleRate);
			e->setTransportClock(clock);
			e->tick();
			speeds.push_back(e->output(static_cast<size_t>(pw::Out::Speed)));
			rotor1.push_back(e->output(static_cast<size_t>(pw::Out::Rotor1)));
			std::vector<float> l(kTick, 0.0f), r(kTick, 0.0f);
			e->processStereo(l.data(), r.data(), kTick);
			for (int i = 0; i < kTick; ++i) {
				silentOut = silentOut && l[static_cast<size_t>(i)] == 0.0f && r[static_cast<size_t>(i)] == 0.0f;
			}
		}
	}
};
pw::Settings clockOnly(float gust) {
	pw::Settings s = base(); // no wind, no breeze
	s.feedClock = true;
	s.rate = divisionNamed("1/4");
	s.gust = gust;
	return s;
}
} // namespace

TEST_CASE("Pinwheel's Clock gusts on silence: each light shoves the rotors at its full Gust, they turn, the outputs move, the sound stays exactly 0") {
	Silent quiet(clockOnly(0.5f));
	quiet.run(static_cast<int>(kSampleRate), true); // up to the first light's kick, the rotor at rest before it
	REQUIRE(quiet.e->lastKickForTest() > 0.0);
	// THE FIRST LIGHT's KICK, RESTATED: Gust x kGustKick, within its seeded spread (1 +- kGustSpread)...
	const double kick = quiet.e->lastKickForTest();
	CHECK(kick >= 0.5 * pw::kGustKick * (1.0 - pw::kGustSpread) - 1e-12);
	CHECK(kick <= 0.5 * pw::kGustKick * (1.0 + pw::kGustSpread) + 1e-12);
	// ...and the speed it leaves: from rest, the free law with no wind for one sample, then kick / M.
	const double mass = pw::massOf(pw::rotorDefaults(0).mass);
	const double want = std::clamp(-pw::kStatic / mass / kSampleRate + kick / mass, 0.0, pw::kMaxSpeed);
	CHECK(quiet.e->kickedSpeedForTest() == doctest::Approx(want).epsilon(1e-12));
	// TWICE THE GUST, TWICE THE KICK, exactly: the spread is the seed's, the same draw.
	Silent twice(clockOnly(1.0f));
	twice.run(static_cast<int>(kSampleRate), true);
	CHECK(twice.e->lastKickForTest() == doctest::Approx(2.0 * kick).epsilon(1e-12));
	// THEN ON THROUGH FOUR LIGHTS.
	quiet.run(static_cast<int>(kSampleRate * 2.0));
	CHECK(quiet.e->gustsForTest() >= 3);
	// THE OUTPUTS CARRY THE MOTION: Speed rises off 0, and Rotor 1's window moves as the ring turns.
	CHECK(*std::max_element(quiet.speeds.begin(), quiet.speeds.end()) > 0.0f);
	std::vector<float> seen = quiet.rotor1;
	std::sort(seen.begin(), seen.end());
	CHECK(std::unique(seen.begin(), seen.end()) - seen.begin() > 10);
	// AND THE SOUND: a chop of silence is silence, exactly.
	CHECK(quiet.silentOut);
	// AWAKE WHILE THE CLOCK CAN TURN THEM, between lights too.
	CHECK(quiet.e->canTurn());
	CHECK(quiet.e->holdsTail());
}

TEST_CASE("Pinwheel with nothing to turn its rotors rests on silence once they stop: Clock off, no Breeze, no Drive, no Governor") {
	pw::Settings s = clockOnly(0.5f);
	Silent quiet(s);
	quiet.run(static_cast<int>(kSampleRate * 1.0)); // kicked
	REQUIRE(quiet.e->canTurn());
	s.feedClock = false; // the Clock off: they coast down
	quiet.e->setTarget(s);
	quiet.run(static_cast<int>(kSampleRate * 30.0));
	CHECK(quiet.e->rotorForTest(0).s == 0.0); // stopped, exactly
	CHECK_FALSE(quiet.e->canTurn());
	CHECK_FALSE(quiet.e->holdsTail()); // rests, with no timeout
	CHECK(quiet.silentOut);
	// AND EACH THING THAT CAN TURN THEM KEEPS IT AWAKE.
	for (const int which : { 0, 1, 2, 3 }) {
		CAPTURE(which);
		pw::Settings t = s;
		if (which == 0) t.feedClock = true;
		if (which == 1) t.breeze = 0.5f;
		if (which == 2) t.rotors[0].drive = true;
		if (which == 3) t.rotors[0].governor = 0.5f;
		quiet.e->setTarget(t);
		CHECK(quiet.e->canTurn());
		quiet.e->setTarget(s);
	}
	// A BREEZE TOO WEAK TO BEAT THE FRICTION turns nothing, and keeps nothing awake.
	pw::Settings weak = s;
	weak.breeze = 0.01f;
	quiet.e->setTarget(weak);
	CHECK_FALSE(quiet.e->canTurn());
}

namespace {
/// THE CROWN ON A SAW AT `hz` for `seconds`, Depth 1 and nothing else acting; each sample's fade read as it is made.
struct CrownRun {
	std::unique_ptr<Engine> e;
	double worstFadeStep = 0.0;
	double worstRing = 0.0;
};
CrownRun crownOn(int num, int den, double hz, double seconds, double thenHz = 0.0) {
	pw::Settings s = base();
	only(s, pw::Effect::Gate, 0.0f);
	s.crownOn = true;
	s.crownNum = num;
	s.crownDen = den;
	s.crownDepth = 1.0f;
	CrownRun run { made(s) };
	const int total = static_cast<int>(seconds * kSampleRate);
	double prev = 1.0;
	double phase = 0.0;
	for (int n = 0; n < total; ++n) {
		const double f = thenHz > 0.0 && n >= total / 2 ? thenHz : hz;
		phase += f / kSampleRate;
		phase -= std::floor(phase);
		const float in = static_cast<float>(0.5 * (2.0 * phase - 1.0));
		float l = in, r = in;
		if (n % kTick == 0) run.e->tick();
		run.e->processStereo(&l, &r, 1);
		const double fade = run.e->lastCrownFadeForTest(); // the fade this sample was rung by
		run.worstFadeStep = std::max(run.worstFadeStep, std::fabs(fade - prev));
		prev = fade;
		// THE RING LAW WITH THE FADE, RESTATED: the sound x ((1 - e) + e cos 2 pi turn), e = Depth x confidence x fade.
		const double amount = static_cast<double>(static_cast<float>(run.e->lastCrownConfidenceForTest()))
		                      * static_cast<double>(static_cast<float>(run.e->lastCrownFadeForTest()));
		const double gain = (1.0 - amount) + amount * std::cos(2.0 * kPi * run.e->lastCrownAngleForTest());
		if (run.e->lastCrownConfidenceForTest() > 0.0) {
			run.worstRing = std::max(run.worstRing, std::fabs(static_cast<double>(l) - static_cast<double>(in) * gain));
		}
	}
	return run;
}
/// THE FADE's SHAPE, RESTATED: 1 below 0.40 x the rate, 0 at 0.45 x it and above, smoothstep between.
double fadeRestated(double hz) {
	const double lo = 0.40 * kSampleRate, hi = 0.45 * kSampleRate;
	if (hz <= lo) return 1.0;
	if (hz >= hi) return 0.0;
	const double x = (hi - hz) / (hi - lo);
	return x * x * (3.0 - 2.0 * x);
}
} // namespace

TEST_CASE("Pinwheel's crown at Numerator 3, Denominator 2 turns at exactly 1.5 x the heard pitch, and rings by the ring law") {
	CrownRun run = crownOn(3, 2, 220.0, 1.0);
	const double heard = run.e->earForTest().hz();
	REQUIRE(heard == doctest::Approx(220.0).epsilon(5e-3));
	CHECK(run.e->crownHzForTest() == heard * 1.5);
	CHECK(pw::crownRatioOf(3, 2) == 1.5);
	CHECK(pw::crownRatioOf(1, 1) == 1.0);
	CHECK(pw::crownRatioOf(32, 1) == 32.0);
	CHECK(pw::crownRatioOf(1, 32) == 1.0 / 32.0);
	CHECK(run.e->crownFadeForTest() == 1.0); // far under the band: the full ring, exactly
	CHECK(run.worstRing < 1e-6);
}

TEST_CASE("Pinwheel's crown near Nyquist fades to the dry sound: the restated smoothstep, landed exactly, and never a step") {
	// 660 Hz x 32 = 21.1 kHz: inside the band (19.2 to 21.6 kHz at 48 kHz), the ring part-faded.
	CrownRun mid = crownOn(32, 1, 660.0, 1.0);
	const double heard = mid.e->earForTest().hz();
	REQUIRE(heard * 32.0 > 0.40 * kSampleRate);
	REQUIRE(heard * 32.0 < 0.45 * kSampleRate);
	// (THE EAR REFINES ITS PITCH every 256 decimated samples, about 21 ms, more than four of the fade's 5 ms time
	// constants: so the fade sits within 2% of where the pitch it last heard puts it.)
	CHECK(mid.e->crownFadeForTest() == doctest::Approx(fadeRestated(heard * 32.0)).epsilon(0.02));
	CHECK(pw::crownNyquistFadeOf(heard * 32.0, kSampleRate) == doctest::Approx(fadeRestated(heard * 32.0)).epsilon(1e-12));
	CHECK(mid.e->crownFadeForTest() > 0.0);
	CHECK(mid.e->crownFadeForTest() < 1.0);
	CHECK(mid.worstRing < 1e-6);
	// 880 Hz x 32 = 28 kHz: past the band, exactly the dry sound.
	CrownRun past = crownOn(32, 1, 880.0, 1.0);
	CHECK(past.e->crownFadeForTest() == 0.0);
	CHECK(past.e->crownHzForTest() <= 0.45 * kSampleRate); // its turn held under the band
	// A PITCH THAT JUMPS ACROSS THE BAND (330 Hz to 880 Hz at x 32): the fade moves by at most its one-pole's step a sample.
	CrownRun jump = crownOn(32, 1, 330.0, 2.0, 880.0);
	CHECK(jump.e->crownFadeForTest() == 0.0);
	const double step = 1.0 - std::exp(-1.0 / (0.005 * kSampleRate));
	CHECK(jump.worstFadeStep > 0.5 * step); // it did move
	CHECK(jump.worstFadeStep <= step * (1.0 + 1e-9) + 1e-7);
	// AND AT 1 : 1 the fade is never touched: 1.0 on every sample.
	CrownRun plain = crownOn(1, 1, 440.0, 0.5);
	CHECK(plain.worstFadeStep == 0.0);
	CHECK(plain.e->crownFadeForTest() == 1.0);
}

namespace {
/// A TONE AT 220 Hz FOR `first` SECONDS, THEN AT 330 Hz FOR `then`: the Crown on or a rotor tracking Pitch, at `glide`
/// (log2 s). `each` sees the engine before and after every tick, with the ear's pitch and the count advanced before it.
struct GlideTick {
	double before = 0.0;   // glideLog2 before the tick
	bool heldBefore = false;
	double earHz = 0.0;    // the ear's pitch while the tick advanced (it moves only in process)
	uint64_t advanced = 0; // samples the tick advanced the rotors by
};
template <class Each>
std::unique_ptr<Engine> glideRun(float glide, bool crown, bool track, double first, double then, Each&& each) {
	pw::Settings s = base();
	only(s, pw::Effect::Gate, 0.0f);
	s.crownOn = crown;
	s.crownGlide = glide;
	if (track) {
		rot(s, 0).track = static_cast<int>(pw::Track::Pitch);
	}
	auto e = made(s);
	const int total = static_cast<int>((first + then) * kSampleRate);
	const int jump = static_cast<int>(first * kSampleRate);
	double phase = 0.0;
	std::vector<float> l(kTick), r(kTick);
	for (int n = 0; n < total; n += kTick) {
		for (int i = 0; i < kTick; ++i) {
			phase += (n + i < jump ? 220.0 : 330.0) / kSampleRate;
			phase -= std::floor(phase);
			l[static_cast<size_t>(i)] = static_cast<float>(0.5 * (2.0 * phase - 1.0));
		}
		r = l;
		GlideTick t { e->glideLog2ForTest(), e->glideHeldForTest(), e->earForTest().hz(), e->advancedForTest() };
		e->tick();
		t.advanced = e->advancedForTest() - t.advanced;
		each(*e, t);
		e->processStereo(l.data(), r.data(), kTick);
	}
	return e;
}
} // namespace

TEST_CASE("Pinwheel's Crown Glide off: the crown and Track read the ear's pitch itself, every jump at once, as before") {
	int checked = 0;
	auto e = glideRun(static_cast<float>(pw::kCrownGlideLog2Min), true, true, 0.6, 0.6, [&](Engine& g, const GlideTick&) {
		CHECK(g.heardHz() == g.earForTest().hz()); // bit for bit
		if (g.earForTest().hz() > 0.0) {
			CHECK(g.crownHzForTest() == g.earForTest().hz());
			++checked;
		}
	});
	CHECK(checked > 100);
	CHECK_FALSE(e->glideHeldForTest()); // off, it keeps nothing
	CHECK(e->earForTest().hz() == doctest::Approx(330.0).epsilon(5e-3));
	CHECK(e->crownHzForTest() == e->earForTest().hz()); // jumped
}

TEST_CASE("Pinwheel's Crown Glide at 100 ms: log2 of the pitch follows the restated one-pole toward the ear's, the crown at its 2 to the power") {
	const float glide = static_cast<float>(std::log2(0.1));
	const double step = 1.0 - std::exp(-1.0 / (0.1 * kSampleRate));
	double worst = 0.0;
	int checked = 0;
	double lagAtJump = -1.0;
	auto e = glideRun(glide, true, false, 0.6, 1.2, [&](Engine& g, const GlideTick& t) {
		if (!t.heldBefore || !(t.earHz > 0.0)) {
			return;
		}
		// THE TICK's SAMPLES, RESTATED: toward log2 of the ear's pitch (constant while the tick advances), by the step a
		// sample, t.advanced times: target + (before - target) x (1 - step)^n.
		const double to = std::log2(t.earHz);
		const double want = to + (t.before - to) * std::pow(1.0 - step, static_cast<double>(t.advanced));
		worst = std::max(worst, std::fabs(g.glideLog2ForTest() - want));
		++checked;
		CHECK(g.crownHzForTest() == std::exp2(g.glideLog2ForTest()));
		if (lagAtJump < 0.0 && t.earHz > 320.0) {
			lagAtJump = to - g.glideLog2ForTest(); // the ear is at the new note; the glide is not
		}
	});
	CHECK(checked > 100);
	CHECK(worst < 1e-9); // (the restatement's pow against the engine's sample-by-sample steps)
	CHECK(lagAtJump > 0.1); // a jump is a slide: more than a tenth of an octave still to go when the ear has it
	// ARRIVED, within a thousandth of an octave (the ear keeps refining its pitch, and the glide follows each refinement).
	CHECK(std::fabs(e->glideLog2ForTest() - std::log2(e->earForTest().hz())) < 1e-3);
}

TEST_CASE("Pinwheel's Crown Glide moves Track at Pitch too: Top follows the glided pitch, the Crown off") {
	const float glide = static_cast<float>(std::log2(0.1));
	const double top = pw::topHzOf(pw::rotorDefaults(0).topRate, 0.5, false, -1);
	double worst = 0.0;
	int checked = 0;
	bool moving = false;
	auto e = glideRun(glide, false, true, 0.6, 0.4, [&](Engine& g, const GlideTick& t) {
		if (!t.heldBefore) {
			return;
		}
		// THE LAW IS SET AT THE TICK's START, from the glided pitch then.
		const double want = std::min(top * std::exp2(t.before) / pw::kTrackRefHz, 4000.0);
		worst = std::max(worst, std::fabs(g.rotorForTest(0).topHz - want) / want);
		moving = moving || std::fabs(std::exp2(t.before) - t.earHz) > 5.0;
		++checked;
	});
	CHECK(checked > 100);
	CHECK(worst < 1e-12);
	CHECK(moving); // a glide was under way while Top was checked, not only the settled pitch
}

TEST_CASE("Pinwheel's Crown Glide holds while nothing is heard: no pitch yet, nothing glided, the crown still") {
	pw::Settings s = base();
	s.crownOn = true;
	s.crownGlide = static_cast<float>(std::log2(0.1));
	auto e = made(s);
	runSilent(*e, 0.5);
	CHECK_FALSE(e->glideHeldForTest());
	CHECK(e->heardHz() == 0.0);
	CHECK(e->crownHzForTest() == 0.0);
}

TEST_CASE("Pinwheel's Track at Pitch follows the Crown's Ratio, the Crown off: Top x the pitch x Ratio over middle C") {
	for (const std::pair<int, int> nd : { std::pair { 2, 1 }, std::pair { 1, 1 }, std::pair { 3, 2 } }) {
		CAPTURE(nd.first);
		CAPTURE(nd.second);
		pw::Settings s = base();
		s.crownOn = false;
		s.crownNum = nd.first;
		s.crownDen = nd.second;
		rot(s, 0).track = static_cast<int>(pw::Track::Pitch);
		auto e = made(s);
		for (int n = 0; n < 48000; ++n) {
			float l = static_cast<float>(0.4 * std::sin(2.0 * kPi * 220.0 * n / kSampleRate)), r = l;
			if (n % kTick == 0) e->tick();
			e->processStereo(&l, &r, 1);
		}
		const double heard = e->earForTest().hz();
		REQUIRE(heard == doctest::Approx(220.0).epsilon(5e-3)); // the ear runs for the tracking, the Crown off
		const double top = pw::topHzOf(rot(s, 0).topRate, 0.5, false, -1); // the fixture's 120 BPM fallback
		const double ratio = static_cast<double>(nd.first) / static_cast<double>(nd.second); // 3 : 2 is exactly 1.5
		const double want = std::min(top * heard * ratio / pw::kTrackRefHz, 4000.0);
		CHECK(e->rotorForTest(0).topHz == doctest::Approx(want).epsilon(1e-9));
	}
}

namespace {
/// A ROTOR SPUN UP ON A BREEZE, THEN COASTING ON SILENCE, the breeze gone: the engine and its settings.
std::unique_ptr<Engine> coasting(pw::Settings& s) {
	s.breeze = 0.8f;
	auto e = made(s);
	std::vector<float> l(kTick), r(kTick);
	for (int b = 0; b < 1500; ++b) {
		std::fill(l.begin(), l.end(), 0.0f);
		r = l;
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
	}
	s.breeze = 0.0f;
	e->setTarget(s);
	for (int b = 0; b < 200; ++b) {
		std::fill(l.begin(), l.end(), 0.0f);
		r = l;
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
	}
	return e;
}
/// A NOTE-ON at the next block's start, and that note's audio (220 Hz at 0.5) for `blocks` ticks; each tick's rotor 1.
std::vector<pw::Pinwheel::RotorState> noteAndAudio(Engine& e, int key, int blocks) {
	device::NoteEvent on {};
	on.kind = device::NoteEvent::Kind::On;
	on.key = static_cast<uint8_t>(key);
	on.velocity = 0.8;
	on.timeSamples = 0;
	e.queueNotes(&on, 1);
	std::vector<pw::Pinwheel::RotorState> out;
	std::vector<float> l(kTick), r(kTick);
	for (int b = 0; b < blocks; ++b) {
		for (int i = 0; i < kTick; ++i) {
			l[static_cast<size_t>(i)] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 220.0 * (b * kTick + i) / kSampleRate));
		}
		r = l;
		e.tick();
		e.processStereo(l.data(), r.data(), kTick);
		out.push_back(e.rotorForTest(0));
	}
	return out;
}
} // namespace

TEST_CASE("Pinwheel: a note never brakes a coasting rotor (Retrig off): Track moving Top carries its turning across, a Notes gust pushes by its kick") {
	// TRACK AT NOTE, A NOTE UNDER MIDDLE C: Top falls by 2^(-3/12); the turns a second carry across and only drag slows them.
	pw::Settings s;
	rot(s, 0).track = static_cast<int>(pw::Track::Note);
	auto e = coasting(s);
	const pw::Pinwheel::RotorState before = e->rotorForTest(0);
	REQUIRE(before.s > 0.3);
	const std::vector<pw::Pinwheel::RotorState> after = noteAndAudio(*e, 57, 40);
	CHECK(after.back().topHz == doctest::Approx(before.topHz * std::exp2(-3.0 / 12.0)).epsilon(1e-9)); // Top did move
	// THE MOST A TICK OF DRAG CAN TAKE, RESTATED at the speed before the note (the fastest it is): 64 samples of the free
	// law's deceleration with no wind, in turns a second, at the larger Top.
	const double mass = pw::massOf(pw::rotorDefaults(0).mass);
	const double c = pw::dragOf(pw::rotorDefaults(0).drag);
	const double decel = (c * before.s + (1.0 - c) * before.s * before.s + pw::kStatic) / mass;
	const double tickDrop = 64.0 * decel / kSampleRate * before.topHz;
	double prev = before.turnHz, worst = 0.0;
	for (const pw::Pinwheel::RotorState& r : after) {
		worst = std::max(worst, prev - r.turnHz);
		prev = r.turnHz;
	}
	CAPTURE(worst);
	CAPTURE(tickDrop);
	CHECK(worst <= tickDrop * 1.01);
	// THE NOTES FEED ON, TRACK OFF: the note is a gust, and the speed rises by its kick over the Mass.
	pw::Settings g;
	g.feedNotes = true;
	auto f = coasting(g);
	const double was = f->rotorForTest(0).s;
	const std::vector<pw::Pinwheel::RotorState> pushed = noteAndAudio(*f, 57, 4);
	REQUIRE(f->lastKickForTest() > 0.0);
	const double kick = f->lastKickForTest() / mass;
	CHECK(f->kickedSpeedForTest() >= was + kick - 64.0 * decel / kSampleRate * 1.01); // up by the kick, less a tick of drag
	CHECK(f->kickedSpeedForTest() <= was + kick + 1e-12);
	double most = 0.0;
	for (const pw::Pinwheel::RotorState& r : pushed) {
		most = std::max(most, r.s);
	}
	CHECK(most > was); // a push, never a cut (it lands after the rotors' look-ahead, within a tick or two)
}

TEST_CASE("Pinwheel: a new note's PITCH never brakes a rotor tracking Pitch: Top follows the ear, the turning carries across") {
	pw::Settings s;
	s.wind = 1.0f;
	s.breeze = 0.0f;
	rot(s, 0).track = static_cast<int>(pw::Track::Pitch);
	auto e = made(s);
	std::vector<float> l(kTick), r(kTick);
	int n = 0;
	const auto tone = [&](double hz, double amp) {
		for (int i = 0; i < kTick; ++i, ++n) {
			l[static_cast<size_t>(i)] = static_cast<float>(amp * std::sin(2.0 * kPi * hz * n / kSampleRate));
		}
		r = l;
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
	};
	for (int b = 0; b < 1500; ++b) tone(330.0, 0.5); // a note that spins it up, Top following its pitch
	const pw::Pinwheel::RotorState before = e->rotorForTest(0);
	REQUIRE(before.s > 0.2);
	// A LOWER NOTE (a fourth down): the ear moves Top down by its ratio. Each tick's turns a second may fall only by drag.
	const double mass = pw::massOf(pw::rotorDefaults(0).mass);
	const double c = pw::dragOf(pw::rotorDefaults(0).drag);
	double prev = before.turnHz, worst = 0.0, topLowest = before.topHz;
	for (int b = 0; b < 400; ++b) {
		tone(247.5, 0.5);
		const pw::Pinwheel::RotorState now = e->rotorForTest(0);
		const double decel = (c * now.s + (1.0 - c) * now.s * now.s + pw::kStatic) / mass;
		worst = std::max(worst, (prev - now.turnHz) - 64.0 * decel / kSampleRate * std::max(now.topHz, before.topHz) * 1.01);
		prev = now.turnHz;
		topLowest = std::min(topLowest, now.topHz);
	}
	CHECK(topLowest < 0.8 * before.topHz); // not vacuous: the ear did move Top down
	CHECK(worst <= 0.0);                   // and no tick lost more turns a second than drag takes
}

TEST_CASE("Pinwheel's Spread: the right ear reads a rotor's petals Spread x a petal on, every effect by its own ear's window; 0 the ears alike, to the bit") {
	// SPREAD 50% WITH FOUR PETALS: the right ear's window at each sample is the ring's at the turn + 1/8.
	pw::Settings s = base();
	s.breeze = 0.6f;
	only(s, pw::Effect::Gate, 1.0f);
	rot(s, 0).petals = 4;
	rot(s, 0).spread = 0.5f;
	auto e = made(s);
	double worstWindow = 0.0, worstGain = 0.0;
	int differ = 0;
	for (int n = 0; n < 48000; ++n) {
		float l = 0.5f, r = 0.5f;
		if (n % kTick == 0) e->tick();
		e->processStereo(&l, &r, 1);
		const pw::Petal* unused = nullptr;
		(void)unused;
		std::array<pw::Petal, pw::kPetalsMax> petals {};
		for (int j = 0; j < 4; ++j) {
			petals[static_cast<size_t>(j)] = e->petalForTest(0, j);
		}
		const double turn = e->lastAngleForTest(0) + 0.125;
		const double want = pw::ringWindowOf(turn - std::floor(turn), 4, petals, e->lastPassHzForTest(0));
		worstWindow = std::max(worstWindow, std::fabs(e->lastShapeRForTest(0) - want));
		// THE GATE BY EACH EAR's WINDOW: the right ear's gain 1 - Depth x its window, the left's by its own.
		const double d = 1.0 * static_cast<double>(s.depth);
		worstGain = std::max(worstGain, std::fabs(e->gateDoesForTest().lastGainR - (1.0 - d * e->lastDriveRForTest(pw::Effect::Gate))));
		differ += l != r ? 1 : 0;
	}
	CHECK(worstWindow < 1e-6);
	CHECK(worstGain < 1e-12);
	CHECK(differ > 1000); // not vacuous: the ears' chops part
	// SPREAD 0: THE EARS ALIKE, BIT FOR BIT, under every effect a rotor routes (Pan aside, which moves both ears at once).
	pw::Settings z = base();
	z.breeze = 0.6f;
	for (const pw::Effect fx : { pw::Effect::Repeat, pw::Effect::Crush, pw::Effect::Filter, pw::Effect::Gate }) {
		eff(z, fx).route = { true, false, false };
		eff(z, fx).depth = fx == pw::Effect::Filter ? 2.0f : 0.8f;
	}
	eff(z, pw::Effect::Filter).v[pw::set::kType] = static_cast<float>(pw::FilterType::LP);
	eff(z, pw::Effect::Crush).v[pw::set::kJitter] = 0.5f;
	auto f = made(z);
	bool alike = true;
	for (int n = 0; n < 48000; ++n) {
		const float x = static_cast<float>(0.4 * std::sin(0.031 * n) + 0.1 * std::sin(0.0017 * n));
		float l = x, r = x;
		if (n % kTick == 0) f->tick();
		f->processStereo(&l, &r, 1);
		alike = alike && l == r && f->lastShapeRForTest(0) == f->lastShapeForTest(0);
	}
	CHECK(alike);
}

TEST_CASE("Pinwheel's rotor outputs carry a right ear while Spread is up: its window the right ear's petals, sample by sample; mono at 0") {
	pw::Settings s = base();
	s.breeze = 0.6f;
	rot(s, 0).petals = 4;
	rot(s, 0).spread = 0.25f;
	auto e = made(s);
	const auto o = static_cast<size_t>(pw::Out::Rotor1);
	double worst = 0.0, worstPair = 0.0;
	int moving = 0;
	for (int b = 0; b < 750; ++b) {
		e->tick();
		std::array<float, device::kTickWindow> left {}, right {};
		REQUIRE(e->renderWindow(o, left.data(), false));
		REQUIRE(e->renderWindow(o, right.data(), true));
		const device::EarPair pair = e->outputPair(o);
		worstPair = std::max({ worstPair, static_cast<double>(std::fabs(pair.left - left.back())), static_cast<double>(std::fabs(pair.right - right.back())) });
		for (int i = 0; i < device::kTickWindow; ++i) {
			float l = 0.0f, r = 0.0f;
			e->processStereo(&l, &r, 1);
			// THE RENDERED RIGHT EAR IS THE CURVE THE RIGHT EAR's SOUND USED (and that is the ring at the turn + 1/16).
			worst = std::max(worst, std::fabs(static_cast<double>(right[static_cast<size_t>(i)]) - e->lastShapeRForTest(0)));
		}
		moving += left != right ? 1 : 0;
	}
	CHECK(worst < 1e-6);
	CHECK(worstPair == 0.0);
	CHECK(moving > 100);
	// AT SPREAD 0 THE PAIR IS THE LEFT, both ears one value.
	pw::Settings z = s;
	z.rotors[0].spread = 0.0f;
	auto f = made(z);
	for (int b = 0; b < 100; ++b) {
		f->tick();
		std::array<float, device::kTickWindow> l {}, r {};
		std::vector<float> a(kTick, 0.0f), c(kTick, 0.0f);
		f->processStereo(a.data(), c.data(), kTick);
		(void)l;
		(void)r;
	}
	const device::EarPair pair = f->outputPair(o);
	CHECK(pair.left == pair.right);
	CHECK(pw::kOutputs[o].pairWhile == pw::rotorControl(0, pw::RField::Spread)); // a pair only while Spread is up
}
