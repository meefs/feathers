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
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// PINWHEEL — every claim is a value: a rotor settling where its law balances, coasting and braking to an exact stop, a
// gust's kick as Gust / Mass says, the governor's lock onto the grid's lines and the Steps ladder's rung (the main
// rotor's, and a Free spinner's its own), a Geared ring's passes at Ratio x the main rotor's, each Does against the
// very curve the tick publishes (Gate, Filter's exact open, Pan's equal power, Crush's bits, Repeat's loop), Air on
// each leading edge, Doppler's delay, the feeds, the mono road, and the tail reaching exact silence.

namespace pw = feathers::fx::pinwheel;
using Engine = pw::Pinwheel;
namespace device = feathers::device;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr int kTick = device::kTickWindow;

/// A QUIET BASE: no wind, no breeze, the wet alone; spinner 1 on (its default: Gate, Geared at 1, one petal).
pw::Settings base() {
	pw::Settings s;
	s.wind = 0.0f;
	s.breeze = 0.0f;
	s.mix = 1.0f;
	return s;
}

pw::SpinnerSettings& sp(pw::Settings& s, int k) {
	return s.spinners[static_cast<size_t>(k)];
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

} // namespace

TEST_CASE("Pinwheel's laws: a rotor balances where freeSpeedOf says, a full wind settles at Top, the petal's shape, the "
          "ladder's hysteresis, Track, the Free offsets, Ratio's whole cycle, Pan's equal power, Crush's bits, Repeat's slice") {
	for (const float drag : { 0.0f, 0.5f, 1.0f }) {
		const double c = pw::dragOf(drag);
		CHECK(pw::freeSpeedOf(1.0 + pw::kStatic, c) == doctest::Approx(1.0).epsilon(1e-12));
		const double s = pw::freeSpeedOf(0.3, c);
		CHECK(s > 0.0);
		CHECK(std::fabs(pw::freeAccelOf(s, 0.3, c, 0.5)) < 1e-12);
		CHECK(pw::freeSpeedOf(0.5 * pw::kStatic, c) == 0.0);
	}
	// THE OUTLINE: 0 at the side, 1 at the centre, for every Edge; round a sin^2, the lotus's S-side then its taper.
	for (const float e : { 0.0f, 0.4f, 1.0f }) {
		CHECK(pw::petalOutlineOf(0.0, e) == 0.0);
		CHECK(pw::petalOutlineOf(1.0, e) == doctest::Approx(1.0).epsilon(1e-12));
	}
	CHECK(pw::petalOutlineOf(0.5, 0.0f) == doctest::Approx(0.5).epsilon(1e-12));
	// THE LOTUS, restated: the bow to kLotusBow of the height by kLotusBowWidth, then the spire to the point.
	{
		const auto lotus = [](double u) {
			const double t = 1.0 - std::min(1.0, u / pw::kLotusBowWidth);
			const double bow = 1.0 - t * t * t;
			const double tau = pw::kLotusTipRound;
			const double spire = 1.0 - (std::pow(1.0 - u + tau, pw::kLotusSpire) - std::pow(tau, pw::kLotusSpire))
			                               / (std::pow(1.0 + tau, pw::kLotusSpire) - std::pow(tau, pw::kLotusSpire));
			return pw::kLotusBow * bow + (1.0 - pw::kLotusBow) * spire;
		};
		for (const double u : { 0.05, 0.25, 0.5, 0.8, 0.99 }) {
			CAPTURE(u);
			CHECK(pw::petalOutlineOf(u, 1.0f) == doctest::Approx(lotus(u)).epsilon(1e-12));
		}
		// AN OGEE: the sides bow out low (concave down), then curve in to the tip (concave up).
		const auto bend = [](double u) {
			const double h = 1.0e-3;
			return pw::petalOutlineOf(u + h, 1.0f) - 2.0 * pw::petalOutlineOf(u, 1.0f) + pw::petalOutlineOf(u - h, 1.0f);
		};
		CHECK(bend(0.1) < 0.0);
		CHECK(bend(0.9) > 0.0);
		// POINTED: steep into the tip, far steeper than the round petal's flat top; and still finite there.
		const double tipSlope = (1.0 - pw::petalOutlineOf(0.999, 1.0f)) / 0.001;
		CHECK(tipSlope > 1.0);
		CHECK((1.0 - pw::petalOutlineOf(0.999, 0.0f)) / 0.001 < 0.01);
		const double atTip = (1.0 - pw::petalOutlineOf(1.0 - 1.0e-7, 1.0f)) / 1.0e-7;
		CHECK(std::isfinite(atTip));
		CHECK(atTip < 1.0e3);
		// THE FLOOR: at a pass fast enough, both steep parts widen to it, so the tip blunts in the sound, never steps.
		CHECK(pw::lotusBowOf(0.3, 0.4) < pw::lotusBowOf(0.3));
		CHECK((1.0 - pw::petalOutlineOf(1.0 - 1.0e-7, 1.0f, 0.05)) / 1.0e-7 < atTip);
	}
	// THE WINDOW IS THE OUTLINE across the petal; the S-side never shorter than kMinEdgeSeconds.
	CHECK(pw::petalShapeOf(0.5, 0.5, 1.0f, 1.0) == doctest::Approx(1.0));
	CHECK(pw::petalShapeOf(0.0, 0.5, 1.0f, 1.0) == 0.0);
	CHECK(pw::petalShapeOf(0.6, 0.5, 0.3f, 1.0) == doctest::Approx(pw::petalOutlineOf(0.6, 0.3f)).epsilon(1e-12));
	CHECK(pw::sideFloorOf(0.5, 100.0) == doctest::Approx(pw::kMinEdgeSeconds * 100.0 / 0.25));
	// TOP: the grid's whole steps, rounded onto them; past 1/32, as set; in Hz over the beat.
	CHECK(pw::topRateOf(0.4f) == 0.0);
	CHECK(pw::topRateOf(2.6f) == 3.0);
	CHECK(pw::topRateOf(4.3f) == doctest::Approx(4.3).epsilon(1e-6));
	CHECK(pw::topHzOf(0.0f, 0.5, false, -1) == doctest::Approx(2.0));
	CHECK(pw::topHzOf(2.0f, 0.4, false, -1) == doctest::Approx(10.0));
	// THE SHARED EFFECTS: Gate's floor, Filter's cutoff (two octaves either way), Crush's balance, Repeat's slice.
	CHECK(pw::gateGainOf(1.0, 1.0f, 0.25f) == doctest::Approx(0.25));
	CHECK(pw::gateGainOf(0.5, 0.8f, 0.0f) == doctest::Approx(0.6));
	CHECK(pw::shadeHzOf(1.0, 1.0f, 0.0f) == doctest::Approx(pw::kShadeOpenHz * std::exp2(-(pw::kShadeOctaves - 2.0))));
	CHECK(pw::shadeHzOf(1.0, 1.0f, 1.0f) == doctest::Approx(pw::kShadeOpenHz * std::exp2(-(pw::kShadeOctaves + 2.0))));
	CHECK(pw::crushBitsShareOf(0.0f) == 1.0);
	CHECK(pw::crushRateShareOf(0.0f) == 0.0);
	CHECK(pw::crushBitsShareOf(1.0f) == 0.0);
	CHECK(pw::crushRateShareOf(1.0f) == 1.0);
	CHECK(pw::crushBitsShareOf(0.5f) == 1.0);
	CHECK(pw::crushRateShareOf(0.5f) == 1.0);
	// THE LADDER AT 120 BPM, in turns: a turn every 4, 2, 1, 1/2, 1/4, 1/8 beats is 0.5 .. 16 turns a second.
	CHECK(pw::rungOf(5.0, 0, 64.0, 0.5, false) == 3);
	CHECK(pw::rungOf(6.0, 3, 64.0, 0.5, false) == 3);
	CHECK(pw::rungOf(7.0, 3, 64.0, 0.5, false) == 4);
	CHECK(pw::topRungOf(5.0, 0.5, false) == 3);
	CHECK(pw::topHzOf(2.0f, 0.5, true, 72) == doctest::Approx(16.0).epsilon(1e-12));
	// THE FREE OFFSETS: 0.5 is the main rotor's own; the ends a quarter and four times; Drag shifted and clamped.
	CHECK(pw::offsetScaleOf(0.5f) == 1.0);
	CHECK(pw::offsetScaleOf(0.0f) == doctest::Approx(0.25));
	CHECK(pw::offsetScaleOf(1.0f) == doctest::Approx(4.0));
	CHECK(pw::offsetDragOf(0.5f, 0.5f) == 0.5f);
	CHECK(pw::offsetDragOf(0.8f, 1.0f) == 1.0f);
	CHECK(pw::offsetDragOf(0.3f, 0.2f) == doctest::Approx(0.0f));
	// EVERY RATIO x 12 IS WHOLE, so a Geared ring's phase is continuous over the main rotor's 12-turn cycle.
	for (const double r : pw::kRatios) {
		CHECK(r * pw::kThetaCycle == std::round(r * pw::kThetaCycle));
	}
	CHECK(pw::ratioOf(pw::kRatioOne) == 1.0);
	// PAN: the centre is the sound itself; a full throw all of the power in one ear.
	CHECK(pw::panGainsOf(0.0).left == doctest::Approx(1.0).epsilon(1e-12));
	CHECK(pw::panGainsOf(0.0).right == doctest::Approx(1.0).epsilon(1e-12));
	CHECK(pw::panGainsOf(1.0).left == doctest::Approx(0.0).epsilon(1e-12));
	CHECK(pw::panGainsOf(1.0).right == doctest::Approx(std::sqrt(2.0)).epsilon(1e-12));
	CHECK(pw::panGainsOf(0.3).left * pw::panGainsOf(0.3).left + pw::panGainsOf(0.3).right * pw::panGainsOf(0.3).right
	      == doctest::Approx(2.0));
	// CRUSH: 3 bits and a 16-sample hold at the full amount; 16 bits and none at none.
	CHECK(pw::crushStepOf(1.0) == doctest::Approx(0.25));
	CHECK(pw::crushStepOf(0.0) == doctest::Approx(std::exp2(-15.0)));
	CHECK(pw::crushHoldOf(1.0) == 16);
	CHECK(pw::crushHoldOf(0.0) == 1);
	// REPEAT's SLICE: on the grid, 1/32 at 120 BPM is 3000 samples; never more than a quarter of the line.
	CHECK(pw::repeatSliceOf(1, 0.5, kSampleRate) == 3000);
	CHECK(pw::repeatSliceOf(0, 0.5, kSampleRate) == 1500);
	CHECK(pw::repeatSliceOf(4, 0.5, kSampleRate) == pw::kRepeatLine / 4);
}

TEST_CASE("Pinwheel's main rotor follows its law: a light rotor in a breeze turns at the speed the law balances at") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	s.mass = -4.0f;
	auto e = made(s);
	runSilent(*e, 2.0);
	const double c = pw::dragOf(s.drag);
	double worst = 0.0;
	for (int k = 0; k < 200; ++k) {
		runSilent(*e, 0.01);
		worst = std::max(worst, std::fabs(e->mainForTest().s - pw::freeSpeedOf(e->driveForTest(), c)));
	}
	CHECK(worst < 0.03);
	CHECK(e->mainForTest().s > 0.7);
}

TEST_CASE("Pinwheel coasts to an exact stop when the wind drops, within the friction's bound") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	s.mass = -4.0f;
	auto e = made(s);
	runSilent(*e, 1.0);
	REQUIRE(e->mainForTest().s > 0.7);
	s.breeze = 0.0f;
	e->setTarget(s);
	runSilent(*e, 0.01);
	CHECK(e->mainForTest().s > 0.0);
	const double c = pw::dragOf(s.drag);
	const double bound = pw::massOf(s.mass) / c * std::log(1.0 + c * pw::kMaxSpeed / pw::kStatic);
	runSilent(*e, bound);
	CHECK(e->mainForTest().s == 0.0);
}

TEST_CASE("Pinwheel's gust kicks every rotor by Gust x kGustKick over its own Mass: a quarter as light, four times the kick") {
	pw::Settings s = base();
	s.gust = 1.0f;
	s.mass = 1.0f; // 2 s: a tick's drag on either rotor is small beside its kick
	sp(s, 1).on = true;
	sp(s, 1).rotor = static_cast<int>(pw::Rotor::Free);
	sp(s, 1).massOff = 0.0f; // a quarter of the main rotor's Mass
	auto e = made(s);
	runSilent(*e, 0.1);
	REQUIRE(e->mainForTest().s == 0.0);
	s.trig = 1.0f;
	e->setTarget(s);
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	e->tick();
	e->processStereo(l.data(), r.data(), kTick);
	CHECK(e->gustsForTest() == 1);
	e->tick();
	const double main = e->mainForTest().s;
	const double light = e->freeForTest(1).s;
	CHECK(main > pw::kGustKick / 2.0 * (1.0 - pw::kGustSpread) * 0.99);
	CHECK(main < pw::kGustKick / 2.0 * (1.0 + pw::kGustSpread));
	CHECK(light == doctest::Approx(4.0 * main).epsilon(3e-3));
}

TEST_CASE("Pinwheel's brake stops every rotor within its Mass / kBrake") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	s.mass = -1.0f;
	sp(s, 2).on = true;
	sp(s, 2).rotor = static_cast<int>(pw::Rotor::Free);
	sp(s, 2).massOff = 1.0f; // four times as heavy
	auto e = made(s);
	runSilent(*e, 8.0);
	REQUIRE(e->mainForTest().s > 0.7);
	REQUIRE(e->freeForTest(2).s > 0.7);
	s.brake = true;
	e->setTarget(s);
	runSilent(*e, pw::massOf(s.mass) / pw::kBrake);
	CHECK(e->mainForTest().s == 0.0);
	CHECK(e->freeForTest(2).s > 0.0); // the heavy one still braking
	runSilent(*e, 3.0 * pw::massOf(s.mass) / pw::kBrake);
	CHECK(e->freeForTest(2).s == 0.0);
}

TEST_CASE("Pinwheel's Gate acts by the very curve its tick publishes: every sample is x (1 - Depth x Pinwheel 1)") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	sp(s, 0).depth = 0.8f;
	sp(s, 0).edge = 0.6f;
	auto e = made(s);
	const Ticked t = runWindowed(*e, pw::Out::Spinner1, 400, 0.5f, 0.5f);
	double worst = 0.0;
	for (size_t i = 0; i < t.window.size(); ++i) {
		const double want = 0.5 * (1.0 - 0.8 * static_cast<double>(t.window[i]));
		worst = std::max({ worst, std::fabs(t.left[i] - want), std::fabs(t.right[i] - want) });
	}
	CHECK(worst < 1e-6);
	CHECK(*std::max_element(t.window.begin(), t.window.end()) > 0.999f);
	CHECK(*std::min_element(t.window.begin(), t.window.end()) == 0.0f);
}

TEST_CASE("Pinwheel's Spin and Speed outputs are the main rotor's own: sin(2 pi turn) and its speed over Top, to 1") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	s.gust = 1.0f;
	s.feedHits = true;
	s.mass = -3.0f;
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
		const double theta = e->mainForTest().theta;
		CHECK(spin[kTick - 1] == doctest::Approx(std::sin(2.0 * kPi * (theta - std::floor(theta)))).epsilon(1e-5));
		CHECK(speed[kTick - 1] == doctest::Approx(std::min(1.0, e->mainForTest().s)).epsilon(1e-6));
		over = over || e->mainForTest().s > 1.0;
		e->processStereo(l.data(), r.data(), kTick);
	}
	CHECK(over);
}

TEST_CASE("Pinwheel's governor at its top locks every turn onto the grid's lines: a turn a beat at Rate 1/4") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	s.governor = 1.0f;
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
			const double theta = e->mainForTest().theta;
			worst = std::max(worst, std::fabs(wrapHalf((beats - std::floor(beats)) - (theta - std::floor(theta)))));
		}
	}
	CHECK(e->mainForTest().turnHz == doctest::Approx(2.0).epsilon(0.01));
	CHECK(worst < 0.01);
}

TEST_CASE("Pinwheel's governor with the transport stopped keeps its own count: still a turn a beat") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	s.governor = 1.0f;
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
	CHECK(e->mainForTest().turnHz == doctest::Approx(2.0).epsilon(0.01));
	CHECK(e->beatsHeadForTest() == doctest::Approx(6000.0 * kTick / (0.5 * kSampleRate)).epsilon(1e-9));
}

TEST_CASE("Pinwheel's Steps: the main rotor holds its rung, and a Free spinner with four times the Top takes its own") {
	pw::Settings s = base();
	s.governor = 1.0f;
	s.steps = true;
	s.drag = 1.0f; // the free speed is the wind less the friction
	s.topRate = 5.0f; // 32 turns a beat: 64 a second at the fallback 120 BPM
	s.mass = -3.0f;
	s.breeze = 0.1f; // 4.2 .. 6.1 turns a second free: rung 3 (4 Hz)
	sp(s, 1).on = true;
	sp(s, 1).rotor = static_cast<int>(pw::Rotor::Free);
	sp(s, 1).topOff = 1.0f; // Top 256: 17 .. 24 a second free, rung 5 (16 Hz)
	auto e = made(s);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	e->setTransportClock(clock);
	runSilent(*e, 3.0);
	CHECK(e->mainForTest().rung == 3);
	CHECK(e->mainForTest().turnHz == doctest::Approx(4.0).epsilon(0.02));
	CHECK(e->freeForTest(1).rung == 5);
	CHECK(e->freeForTest(1).turnHz == doctest::Approx(16.0).epsilon(0.02));
	s.triplet = true; // the main rotor's rung 3 x 3/2
	e->setTarget(s);
	runSilent(*e, 3.0);
	CHECK(e->mainForTest().turnHz == doctest::Approx(6.0).epsilon(0.02));
}

TEST_CASE("Pinwheel's Geared rings pass at Petals x Ratio x the main rotor's turns: 1, then 2 x 3 at Ratio 2") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	s.topRate = 3.0f; // 1/32: 16 turns a second, so there are passes to count
	sp(s, 0).depth = 0.0f;
	sp(s, 0).petals = 1;
	sp(s, 1).on = true;
	sp(s, 1).does = static_cast<int>(pw::Does::Gate);
	sp(s, 1).depth = 0.0f;
	sp(s, 1).petals = 3;
	sp(s, 1).ratio = 4; // 2
	sp(s, 2).on = true;
	sp(s, 2).does = static_cast<int>(pw::Does::Gate);
	sp(s, 2).depth = 0.0f;
	sp(s, 2).petals = 1;
	sp(s, 2).ratio = 1; // 1/3
	auto a = made(s);
	auto b = made(s);
	auto c = made(s);
	const Ticked one = runWindowed(*a, pw::Out::Spinner1, 3000, 0.0f, 0.0f);
	const Ticked two = runWindowed(*b, pw::Out::Spinner2, 3000, 0.0f, 0.0f);
	const Ticked three = runWindowed(*c, pw::Out::Spinner3, 3000, 0.0f, 0.0f);
	const int n1 = leadingEdges(one.window);
	REQUIRE(n1 > 15);
	CHECK(std::abs(leadingEdges(two.window) - 6 * n1) <= 6);
	CHECK(std::abs(3 * leadingEdges(three.window) - n1) <= 3);
}

TEST_CASE("Pinwheel's Free spinner has its own rotor: four times the Top settles four times as fast; Geared, it is the main's") {
	pw::Settings s = base();
	s.breeze = 1.0f;
	s.mass = -4.0f;
	s.topRate = 2.0f; // 8 turns a second
	sp(s, 1).on = true;
	sp(s, 1).rotor = static_cast<int>(pw::Rotor::Free);
	sp(s, 1).topOff = 1.0f;
	sp(s, 1).massOff = 0.25f;
	auto e = made(s);
	runSilent(*e, 2.0);
	const double mainHz = e->mainForTest().turnHz;
	CHECK(mainHz > 0.7 * 8.0);
	CHECK(e->freeForTest(1).turnHz == doctest::Approx(4.0 * mainHz).epsilon(0.1));
	// GEARED, ITS OWN ROTOR IS NOT RUN.
	sp(s, 1).rotor = static_cast<int>(pw::Rotor::Geared);
	auto g = made(s);
	runSilent(*g, 2.0);
	CHECK(g->freeForTest(1).s == 0.0);
}

TEST_CASE("Pinwheel's Filter: an open petal is the sound itself, exactly, and a covering one darkens it") {
	pw::Settings s = base();
	s.breeze = 0.4f;
	s.topRate = 2.0f;
	sp(s, 0).does = static_cast<int>(pw::Does::Filter);
	sp(s, 0).depth = 1.0f;
	s.filterReso = 0.5f;
	auto e = made(s);
	size_t open = 0, openExact = 0, closed = 0, closedDiffer = 0, at = 0;
	std::array<float, kTick> w {};
	for (int block = 0; block < 300; ++block) {
		e->tick();
		REQUIRE(e->renderWindow(static_cast<size_t>(pw::Out::Spinner1), w.data()));
		std::vector<float> in(kTick);
		for (size_t i = 0; i < static_cast<size_t>(kTick); ++i) {
			in[i] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 3000.0 * static_cast<double>(at + i) / kSampleRate));
		}
		std::vector<float> l = in;
		std::vector<float> r = in;
		e->processStereo(l.data(), r.data(), kTick);
		for (size_t i = 0; i < static_cast<size_t>(kTick); ++i) {
			if (w[i] == 0.0f) {
				++open;
				openExact += l[i] == in[i] ? 1 : 0;
			}
			else if (w[i] > 0.8f) {
				++closed;
				closedDiffer += std::fabs(l[i] - in[i]) > 0.05f ? 1 : 0;
			}
		}
		at += kTick;
	}
	CHECK(open > 1000);
	CHECK(openExact == open);
	CHECK(closed > 500);
	CHECK(closedDiffer > closed / 2);
}

TEST_CASE("Pinwheel's Pan: each pass throws the sound the other way by Depth x the window, at equal power") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	sp(s, 0).does = static_cast<int>(pw::Does::Pan);
	sp(s, 0).depth = 1.0f;
	sp(s, 0).edge = 0.0f;
	auto e = made(s);
	// TWO EARS APART (0.5 and 0.1), so each leans into their mid (0.3) by the throw before it is gained.
	const Ticked t = runWindowed(*e, pw::Out::Spinner1, 1000, 0.5f, 0.1f);
	double worst = 0.0;
	int lefts = 0, rights = 0;
	const auto want = [](double p, bool leftEar) {
		const pw::PanGains g = pw::panGainsOf(p);
		const double x = leftEar ? 0.5 : 0.1;
		return (leftEar ? g.left : g.right) * (x + std::fabs(p) * (0.3 - x)); // the lean is the throw itself
	};
	for (size_t i = 0; i < t.window.size(); ++i) {
		const double p = t.window[i];
		const double errR = std::max(std::fabs(t.left[i] - want(p, true)), std::fabs(t.right[i] - want(p, false)));
		const double errL = std::max(std::fabs(t.left[i] - want(-p, true)), std::fabs(t.right[i] - want(-p, false)));
		worst = std::max(worst, std::min(errR, errL));
		if (p > 0.9) {
			lefts += t.left[i] > 4.0f * t.right[i] ? 1 : 0;
			rights += t.right[i] > t.left[i] ? 1 : 0;
		}
		if (p == 0.0) {
			CHECK(t.left[i] == 0.5f);
			CHECK(t.right[i] == 0.1f);
		}
	}
	CHECK(worst < 1e-6);
	CHECK(lefts > 100);
	CHECK(rights > 100);
}

TEST_CASE("Pinwheel's Crush: where the petal is whole the sound is held on a 3-bit grid; where it is absent, untouched") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	s.topRate = 1.0f;
	sp(s, 0).does = static_cast<int>(pw::Does::Crush);
	sp(s, 0).depth = 1.0f;
	sp(s, 0).edge = 1.0f;
	sp(s, 0).width = 0.8f;
	sp(s, 0).petals = 1;
	auto e = made(s);
	std::array<float, kTick> w {};
	size_t whole = 0, onGrid = 0, absent = 0, exact = 0, at = 0;
	int run = 0;
	for (int block = 0; block < 600; ++block) {
		e->tick();
		REQUIRE(e->renderWindow(static_cast<size_t>(pw::Out::Spinner1), w.data()));
		std::vector<float> in(kTick);
		for (size_t i = 0; i < static_cast<size_t>(kTick); ++i) {
			in[i] = static_cast<float>(0.7 * std::sin(2.0 * kPi * 200.0 * static_cast<double>(at + i) / kSampleRate));
		}
		std::vector<float> l = in;
		std::vector<float> r = in;
		e->processStereo(l.data(), r.data(), kTick);
		for (size_t i = 0; i < static_cast<size_t>(kTick); ++i) {
			// THE BITS ARE WHOLE, so 3 wherever the petal is past 16 - 13 a = 3.5 (a over 0.962): there for a hold at least,
			// the held value was taken on the 3-bit grid (before that, a finer step's may stand).
			run = w[i] > 0.97f ? run + 1 : 0;
			if (run > pw::crushHoldOf(1.0)) {
				++whole;
				onGrid += std::fabs(l[i] / 0.25 - std::round(l[i] / 0.25)) < 1e-6 ? 1 : 0;
			}
			else if (w[i] == 0.0f) {
				++absent;
				exact += l[i] == in[i] ? 1 : 0;
			}
		}
		at += kTick;
	}
	CHECK(whole > 200); // the ogee's tip is pointed: few samples sit at its top
	CHECK(onGrid == whole);
	CHECK(absent > 1000);
	CHECK(exact == absent);
}

TEST_CASE("Pinwheel's Repeat: each petal's first slice is the sound itself, then it loops, every slice again to the sample") {
	pw::Settings s = base();
	s.breeze = 0.2f;
	s.topRate = 1.0f; // a turn every 1/8: slow, long petals
	sp(s, 0).does = static_cast<int>(pw::Does::Repeat);
	sp(s, 0).depth = 1.0f;
	sp(s, 0).edge = 1.0f;
	sp(s, 0).width = 0.9f;
	auto e = made(s);
	const double step = 1.0e-4;
	const int seam = static_cast<int>(std::lround(pw::kRepeatSeamSeconds * kSampleRate));
	int firstExact = 0, firstAll = 0, loopExact = 0, loopAll = 0;
	int tSince = -1;
	int startWas = -1;
	float prev = 0.0f;
	std::vector<float> outHist;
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
		// SINCE THE SLICE BEGAN: a leading edge, or the engine catching a slice afresh (one held past half its line).
		const int startNow = e->repeatForTest(0).startForTest();
		tSince = shape > 0.0 ? ((prev == 0.0f || startNow != startWas) ? 0 : tSince + 1) : -1;
		startWas = startNow;
		prev = static_cast<float>(shape);
		outHist.push_back(l);
		const double roll = e->repeatForTest(0).lastRollForTest();
		rollHist.push_back(roll);
		// THE SOUND IS THE ROLL BLENDED IN BY DEPTH x SHAPE, every covered sample.
		if (shape > 0.0) {
			worstMix = std::max(worstMix, std::fabs(static_cast<double>(l) - (in + shape * (roll - in))));
		}
		if (shape <= 0.0 || tSince < 0 || n < 48000) {
			continue;
		}
		const int slice = e->repeatForTest(0).sliceForTest();
		if (tSince < slice) {
			++firstAll;
			firstExact += roll == static_cast<double>(in) ? 1 : 0;
		}
		else if (tSince % slice >= seam) {
			++loopAll;
			const bool ok = std::fabs(roll - rollHist[rollHist.size() - 1 - static_cast<size_t>(slice)]) < 1e-6;
			loopExact += ok ? 1 : 0;
		}
	}
	CHECK(firstAll > 1000);
	CHECK(firstExact == firstAll);
	CHECK(loopAll > 1000);
	CHECK(loopExact == loopAll);
	CHECK(worstMix < 1e-6);
}

TEST_CASE("Pinwheel's Air breathes once on every petal's leading edge, every spinner on, and not at all over silence") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	s.air = 1.0f;
	sp(s, 0).depth = 0.0f;
	sp(s, 1).on = true;
	sp(s, 1).depth = 0.0f;
	sp(s, 1).ratio = 4; // 2
	auto e = made(s);
	auto w1 = made(s);
	auto w2 = made(s);
	const Ticked t1 = runWindowed(*w1, pw::Out::Spinner1, 1500, 0.0f, 0.0f);
	const Ticked t2 = runWindowed(*w2, pw::Out::Spinner2, 1500, 0.0f, 0.0f);
	std::vector<float> l(1500 * kTick);
	for (size_t i = 0; i < l.size(); ++i) {
		l[i] = static_cast<float>(0.3 * std::sin(2.0 * kPi * 220.0 * static_cast<double>(i) / kSampleRate));
	}
	std::vector<float> r = l;
	runTicked(*e, l, r);
	CHECK(static_cast<int>(e->breathsForTest()) == leadingEdges(t1.window) + leadingEdges(t2.window));
	// OVER SILENCE THE AIR IS SILENT, the rotors turning all the while.
	auto quiet = made(s);
	std::vector<float> zl(48000, 0.0f);
	std::vector<float> zr = zl;
	runTicked(*quiet, zl, zr);
	CHECK(std::all_of(zl.begin(), zl.end(), [](float v) { return v == 0.0f; }));
	CHECK(quiet->breathsForTest() > 0);
}

TEST_CASE("Pinwheel with every spinner off, no Doppler and no Air is the sound itself, to the bit") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	sp(s, 0).on = false;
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
	// AND AN OFF SPINNER PUBLISHES NO PETALS: its window is closed, every sample.
	std::array<float, kTick> w {};
	for (int k = 0; k < 50; ++k) {
		e->tick();
		REQUIRE(e->renderWindow(static_cast<size_t>(pw::Out::Spinner1), w.data()));
		CHECK(std::all_of(w.begin(), w.end(), [](float v) { return v == 0.0f; }));
		std::vector<float> bl(kTick, 0.0f);
		std::vector<float> br = bl;
		e->processStereo(bl.data(), br.data(), kTick);
	}
}

TEST_CASE("Pinwheel's Doppler delays both ears by Doppler x kDopplerSeconds x (1 - cos(2 pi turn)) / 2") {
	pw::Settings s = base();
	s.breeze = 0.6f;
	s.doppler = 1.0f;
	sp(s, 0).on = false;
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

TEST_CASE("Pinwheel's feeds: every hit, every note is one gust; Track moves Top with the note") {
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
		CHECK(e->mainForTest().s > 0.0);
	}
	SUBCASE("notes and Track") {
		pw::Settings s = base();
		s.feedNotes = true;
		s.track = true;
		s.topRate = 2.0f; // 1/16: 8 Hz at 120 BPM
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
		CHECK(e->gustsForTest() == 1);
		REQUIRE(cap.values.size() == static_cast<size_t>(pw::Reading::kCount));
		CHECK(cap.values[static_cast<size_t>(pw::Reading::TopHz)] == doctest::Approx(16.0));
	}
}

TEST_CASE("Pinwheel's mono road is the stereo road's left, to the bit") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	s.doppler = 0.5f;
	s.air = 0.5f;
	sp(s, 0).does = static_cast<int>(pw::Does::Filter);
	sp(s, 1).on = true;
	sp(s, 2).on = true;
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

TEST_CASE("Pinwheel's tail: when the sound stops the output reaches exact silence, the rotors still turning") {
	pw::Settings s = base();
	s.breeze = 0.3f;
	s.doppler = 0.6f;
	s.air = 1.0f;
	s.hpWet = 7.0f;
	s.subThru = true;
	sp(s, 0).does = static_cast<int>(pw::Does::Filter);
	s.filterReso = 1.0f;
	sp(s, 1).on = true;  // Pan
	sp(s, 2).on = true;  // Repeat
	sp(s, 2).rotor = static_cast<int>(pw::Rotor::Free);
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
	CHECK_FALSE(e->holdsTail());
	CHECK(e->mainForTest().s > 0.0);
}

TEST_CASE("Pinwheel without a tick advances its own rotors, and with one never computes a sample twice") {
	pw::Settings s = base();
	s.breeze = 0.5f;
	auto e = made(s);
	std::vector<float> l(1000, 0.25f);
	std::vector<float> r = l;
	e->processStereo(l.data(), r.data(), 1000);
	CHECK(e->mainForTest().s > 0.0);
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

TEST_CASE("Pinwheel's Edge is the petal's outline: every sample's window is petalOutlineOf across the petal at its phase") {
	for (const float edge : { 0.0f, 0.5f, 1.0f }) {
		CAPTURE(edge);
		pw::Settings s = base();
		s.breeze = 0.6f;
		sp(s, 0).edge = edge;
		sp(s, 0).width = 0.7f;
		sp(s, 0).depth = 0.0f;
		auto e = made(s);
		double worst = 0.0;
		int inside = 0;
		for (int n = 0; n < 48000; ++n) {
			float l = 0.0f;
			float r = 0.0f;
			if (n % kTick == 0) {
				e->tick();
			}
			e->processStereo(&l, &r, 1);
			const double phase = e->lastPhaseForTest(0);
			const double u = pw::acrossOf(phase, pw::petalWidthOf(0.7f));
			// RESTATED: the outline's own formula, its steep parts floored for the pass rate.
			double want = 0.0;
			if (u >= 0.0) {
				const double x = u;
				const double round = std::pow(std::sin(0.5 * kPi * x), 2.0);
				const double floorU = pw::kMinEdgeSeconds * e->lastPassHzForTest(0) / (0.5 * pw::petalWidthOf(0.7f));
				const double bw = std::min(1.0, std::max(pw::kLotusBowWidth, floorU));
				const double t = 1.0 - std::min(1.0, x / bw);
				const double tau = std::max(pw::kLotusTipRound, floorU);
				const double spire = 1.0 - (std::pow(1.0 - x + tau, pw::kLotusSpire) - std::pow(tau, pw::kLotusSpire))
				                               / (std::pow(1.0 + tau, pw::kLotusSpire) - std::pow(tau, pw::kLotusSpire));
				const double lotus = pw::kLotusBow * (1.0 - t * t * t) + (1.0 - pw::kLotusBow) * spire;
				want = round + edge * (lotus - round);
				++inside;
			}
			worst = std::max(worst, std::fabs(e->lastShapeForTest(0) - want));
		}
		CHECK(inside > 1000);
		CHECK(worst < 1e-5);
	}
}

TEST_CASE("Pinwheel's Top is on the grid: 1/16 plays 4 turns a beat at the song's tempo, and reads 1/16, or Hz with no tempo") {
	pw::Settings s = base();
	s.topRate = 1.6f; // rounds onto 1/16
	auto e = made(s);
	Capture cap;
	e->setReadingsSink(device::ReadingsSink { &cap, &Capture::publish });
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.4); // 150 BPM
	e->setTransportClock(clock);
	runSilent(*e, 0.01);
	REQUIRE(cap.values.size() == static_cast<size_t>(pw::Reading::kCount));
	CHECK(cap.values[static_cast<size_t>(pw::Reading::TopHz)] == doctest::Approx(4.0 / 0.4));
	CHECK(cap.values[static_cast<size_t>(pw::Reading::HaveTempo)] == 1.0f);
	struct View {
		std::vector<float>* readings;
	} v { &cap.values };
	device::TextView view {};
	view.host = &v;
	view.readingCount = [](const void* h) { return static_cast<const View*>(h)->readings->size(); };
	view.reading = [](const void* h, size_t i) { return (*static_cast<const View*>(h)->readings)[i]; };
	char out[32] = {};
	REQUIRE(pw::kTextOps.format(static_cast<size_t>(pw::Param::Top), 1.6, view, out, sizeof out));
	CHECK(std::string(out) == "1/16");
	REQUIRE(pw::kTextOps.format(static_cast<size_t>(pw::Param::Top), 4.0, view, out, sizeof out));
	CHECK(std::string(out) == "40.0 Hz"); // 16 turns a beat past the grid, at 150 BPM
	// NO TEMPO: Hz, at the engine's fallback beat.
	auto none = made(s);
	Capture cap2;
	none->setReadingsSink(device::ReadingsSink { &cap2, &Capture::publish });
	runSilent(*none, 0.01);
	CHECK(cap2.values[static_cast<size_t>(pw::Reading::HaveTempo)] == 0.0f);
	v.readings = &cap2.values;
	REQUIRE(pw::kTextOps.format(static_cast<size_t>(pw::Param::Top), 1.6, view, out, sizeof out));
	CHECK(std::string(out) == "8.00 Hz");
}

TEST_CASE("Pinwheel's shared EFFECTS: Gate's floor, Pan's spread, Crush's bits against its rate, Repeat's slice on the grid") {
	SUBCASE("gate floor") {
		pw::Settings s = base();
		s.breeze = 0.5f;
		s.gateFloor = 0.25f;
		sp(s, 0).depth = 1.0f;
		auto e = made(s);
		const Ticked t = runWindowed(*e, pw::Out::Spinner1, 300, 0.5f, 0.5f);
		double worst = 0.0;
		for (size_t i = 0; i < t.window.size(); ++i) {
			worst = std::max(worst, std::fabs(t.left[i] - 0.5 * (1.0 - t.window[i] * 0.75)));
		}
		CHECK(worst < 1e-6);
		CHECK(*std::min_element(t.left.begin(), t.left.end()) == doctest::Approx(0.125f).epsilon(1e-3)); // the tip, sampled near its point
	}
	SUBCASE("pan spread") {
		pw::Settings s = base();
		s.breeze = 0.5f;
		s.panSpread = 0.5f;
		sp(s, 0).does = static_cast<int>(pw::Does::Pan);
		sp(s, 0).depth = 1.0f;
		auto e = made(s);
		const Ticked t = runWindowed(*e, pw::Out::Spinner1, 600, 0.5f, 0.5f);
		double worst = 0.0;
		for (size_t i = 0; i < t.window.size(); ++i) {
			const double p = 0.5 * t.window[i]; // the throw, halved by Spread
			const auto g = [](double q) { return std::sqrt(2.0) * std::cos(0.25 * kPi * (1.0 + q)); };
			const double errA = std::fabs(t.left[i] - 0.5 * g(p));
			const double errB = std::fabs(t.left[i] - 0.5 * g(-p));
			worst = std::max(worst, std::min(errA, errB));
		}
		CHECK(worst < 1e-6);
	}
	SUBCASE("crush balance") {
		// WHERE THE PETAL IS NEARLY WHOLE (its bits 3): bits only, every sample is the input on the 3-bit grid AT THAT
		// SAMPLE (no hold); rate only, every sample is one of the last kCrushHold + 1 inputs as they came (a hold, no grid).
		const auto run = [](float balance, int& whole, int& quantised, int& heldRaw) {
			pw::Settings s = base();
			s.breeze = 0.3f;
			s.topRate = 1.0f;
			s.crushBalance = balance;
			sp(s, 0).does = static_cast<int>(pw::Does::Crush);
			sp(s, 0).depth = 1.0f;
			sp(s, 0).edge = 1.0f;
			sp(s, 0).width = 0.9f;
			sp(s, 0).petals = 1;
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
		CHECK(whole > 1000);
		CHECK(quantised == whole);
		run(1.0f, whole, quantised, heldRaw);
		CHECK(whole > 1000);
		CHECK(heldRaw == whole);
		CHECK(quantised < whole / 4);
	}
	SUBCASE("repeat slice") {
		for (int slice = 0; slice < 5; ++slice) {
			CAPTURE(slice);
			pw::Settings s = base();
			s.breeze = 0.3f;
			s.repeatSlice = slice;
			sp(s, 0).does = static_cast<int>(pw::Does::Repeat);
			auto e = made(s);
			device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.4);
			e->setTransportClock(clock);
			std::vector<float> l(48000, 0.1f);
			std::vector<float> r = l;
			runTicked(*e, l, r);
			CHECK(e->repeatForTest(0).sliceForTest() == pw::repeatSliceOf(slice, 0.4, kSampleRate));
		}
	}
}

TEST_CASE("Pinwheel's Repeat never loops one slice for ever: braked to a stop mid-petal, it catches the silence afresh") {
	pw::Settings s = base();
	s.breeze = 0.6f;
	sp(s, 0).does = static_cast<int>(pw::Does::Repeat);
	sp(s, 0).depth = 1.0f;
	sp(s, 0).width = 1.0f; // a petal nearly all the way round: it stops under one
	sp(s, 0).petals = 1;
	auto e = made(s);
	std::vector<float> l(48000);
	uint32_t x = 7u;
	for (float& v : l) {
		x = x * 1664525u + 1013904223u;
		v = static_cast<float>((static_cast<double>(x >> 8) / 16777216.0 * 2.0 - 1.0) * 0.5);
	}
	std::vector<float> r = l;
	runTicked(*e, l, r);
	// BRAKED WHILE THE SOUND STILL PLAYS, so the petal it stops under caught a slice of it.
	s.brake = true;
	e->setTarget(s);
	std::vector<float> more(l.begin(), l.begin() + 24000);
	std::vector<float> moreR = more;
	runTicked(*e, more, moreR);
	REQUIRE(e->mainForTest().s == 0.0);
	// STOPPED UNDER IT WITH THE SOUND STILL COMING: the slice it loops is never older than half its line, so the line is
	// never written over a slice still read.
	int worstAge = 0;
	for (int block = 0; block < 2 * 48000 / kTick; ++block) {
		std::vector<float> bl(l.begin() + (block * kTick) % 40000, l.begin() + (block * kTick) % 40000 + kTick);
		std::vector<float> br = bl;
		e->tick();
		e->processStereo(bl.data(), br.data(), kTick);
		const pw::RepeatDoes& rd = e->repeatForTest(0);
		worstAge = std::max(worstAge, (rd.writeForTest() - rd.startForTest()) & (pw::kRepeatLine - 1));
	}
	CHECK(worstAge <= pw::kRepeatHold + kTick);
	std::vector<float> quiet(static_cast<size_t>(kSampleRate * 2), 0.0f);
	std::vector<float> qr = quiet;
	runTicked(*e, quiet, qr);
	REQUIRE(e->lastShapeForTest(0) > 0.0); // stopped under the petal
	REQUIRE(e->repeatForTest(0).covering);
	size_t last = 0;
	for (size_t i = 0; i < quiet.size(); ++i) {
		if (quiet[i] != 0.0f) {
			last = i;
		}
	}
	// HALF THE LINE AFTER THE LAST SLICE BEGAN (0.34 s), the slice is caught afresh: of silence.
	CHECK(last < static_cast<size_t>(1.0 * kSampleRate));
}

TEST_CASE("every control's row is its own: Pinwheel's keys, by Param, restated") {
	std::vector<std::pair<pw::Param, std::string>> keys {
		{ pw::Param::Enabled, "pinwheel_enabled" }, { pw::Param::FeedHits, "pinwheel_hits" },
		{ pw::Param::FeedClock, "pinwheel_clock" }, { pw::Param::FeedNotes, "pinwheel_notes" },
		{ pw::Param::Rate, "pinwheel_rate" },       { pw::Param::Poisson, "pinwheel_poisson" },
		{ pw::Param::Trig, "pinwheel_trig" },       { pw::Param::Wind, "pinwheel_wind" },
		{ pw::Param::Gust, "pinwheel_gust" },       { pw::Param::Breeze, "pinwheel_breeze" },
		{ pw::Param::Mass, "pinwheel_mass" },       { pw::Param::Drag, "pinwheel_drag" },
		{ pw::Param::Top, "pinwheel_top_rate" },    { pw::Param::Track, "pinwheel_track" },
		{ pw::Param::Governor, "pinwheel_governor" }, { pw::Param::Steps, "pinwheel_steps" },
		{ pw::Param::Triplet, "pinwheel_triplet" }, { pw::Param::Brake, "pinwheel_brake" },
		{ pw::Param::Doppler, "pinwheel_doppler" }, { pw::Param::Air, "pinwheel_air" },
		{ pw::Param::FilterCutoff, "pinwheel_filter_cutoff" }, { pw::Param::FilterReso, "pinwheel_filter_reso" },
		{ pw::Param::CrushBalance, "pinwheel_crush_balance" }, { pw::Param::RepeatSlice, "pinwheel_repeat_slice" },
		{ pw::Param::PanSpread, "pinwheel_pan_spread" },  { pw::Param::GateFloor, "pinwheel_gate_floor" },
		{ pw::Param::HpWet, "pinwheel_hp_wet" },    { pw::Param::SubThru, "pinwheel_sub_thru" },
		{ pw::Param::Mix, "pinwheel_mix" },         { pw::Param::Dub, "pinwheel_dub" },
		{ pw::Param::Seed, "pinwheel_seed" },
	};
	const char* fields[] = { "on", "rotor", "ratio", "mass", "drag", "top", "petals", "width", "edge", "does", "depth" };
	for (int k = 0; k < pw::kSpinners; ++k) {
		for (int f = 0; f < pw::kSpinnerFields; ++f) {
			keys.push_back({ static_cast<pw::Param>(18 + 11 * k + f), "pinwheel_s" + std::to_string(k + 1) + "_" + fields[f] });
		}
	}
	REQUIRE(keys.size() == static_cast<size_t>(pw::Param::kCount));
	for (const auto& [p, key] : keys) {
		CHECK(std::string(pw::kParamDescs[static_cast<size_t>(p)].key) == key);
	}
	// THE DEFAULTS, as briefed: spinner 1 on, Gate, Geared at 1; 2 and 3 off.
	const pw::Settings d;
	CHECK(d.spinners[0].on);
	CHECK(d.spinners[0].does == static_cast<int>(pw::Does::Gate));
	CHECK(d.spinners[0].rotor == static_cast<int>(pw::Rotor::Geared));
	CHECK(pw::ratioOf(d.spinners[0].ratio) == 1.0);
	CHECK_FALSE(d.spinners[1].on);
	CHECK_FALSE(d.spinners[2].on);
	// FOUR PETALS ON EVERY SPINNER, Top at 1/4: out of the box, sixteenths.
	for (const pw::SpinnerSettings& spn : d.spinners) {
		CHECK(spn.petals == 4);
	}
	CHECK(pw::topRateOf(d.topRate) == 0.0);
	// AND THE ROW ROUND-TRIPS A STATE THAT IS NOTHING LIKE THE DEFAULT.
	pw::State st;
	st.settings.feedNotes = true;
	st.settings.rate = 15;
	st.settings.steps = false;
	st.settings.triplet = true;
	st.settings.spinners[2].on = true;
	st.settings.spinners[2].rotor = 1;
	st.settings.spinners[2].massOff = 0.1f;
	st.settings.spinners[1].petals = 7;
	st.settings.spinners[1].does = 3;
	st.settings.dub = true;
	st.settings.seed = 42;
	const pw::Row row = pw::rowOf(st);
	CHECK(pw::stateOf(row, row.size()) == st);
}
