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

#include "fx/windmill/windmill.h"
#include "fx/windmill/windmill_types.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

// WINDMILL — every claim is a value: the rotor settling where its law balances, coasting and braking to an exact stop,
// a gust's kick as Gust / Mass says, the governor's lock onto the grid's lines, the Steps ladder's rung, the sound cut by
// the very curve the tick publishes, the Filter's exact open, Doppler's delay, the creak's teeth, the feeds, the mono
// road, and the tail reaching exact silence.

namespace windmill = feathers::fx::windmill;
using Engine = windmill::Windmill;
namespace device = feathers::device;

namespace {

constexpr double kSampleRate = 48000.0;
constexpr double kPi = 3.14159265358979323846;
constexpr int kTick = device::kTickWindow;

/// A QUIET BASE: no wind, no breeze, nothing around you, the wet alone.
windmill::Settings base() {
	windmill::Settings s;
	s.wind = 0.0f;
	s.breeze = 0.0f;
	s.circle = 0.0f;
	s.doppler = 0.0f;
	s.mix = 1.0f;
	return s;
}

std::unique_ptr<Engine> made(const windmill::Settings& s) {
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

struct Capture {
	std::vector<float> values;
	static void publish(void* context, const float* v, size_t n) {
		auto* c = static_cast<Capture*>(context);
		c->values.assign(v, v + n);
	}
};

} // namespace

TEST_CASE("Windmill's laws: the free rotor balances where freeSpeedOf says, a full wind settles at Top, the sail's shape, "
          "the edge's floor, the ladder's rungs and their hysteresis, Track's transposition") {
	for (const float drag : { 0.0f, 0.5f, 1.0f }) {
		const double c = windmill::dragOf(drag);
		// A FULL WIND (1, over the friction) SETTLES AT TOP: c x 1 + (1 - c) x 1 = 1.
		CHECK(windmill::freeSpeedOf(1.0 + windmill::kStatic, c) == doctest::Approx(1.0).epsilon(1e-12));
		// WHERE IT SETTLES, THE LAW BALANCES.
		const double s = windmill::freeSpeedOf(0.3, c);
		CHECK(s > 0.0);
		CHECK(std::fabs(windmill::freeAccelOf(s, 0.3, c, 0.5)) < 1e-12);
		// UNDER THE FRICTION, NOTHING TURNS.
		CHECK(windmill::freeSpeedOf(0.5 * windmill::kStatic, c) == 0.0);
	}
	CHECK(windmill::dragOf(0.0f) == doctest::Approx(windmill::kDragMin));
	CHECK(windmill::dragOf(1.0f) == doctest::Approx(1.0));

	// A SAIL OF WIDTH 0.5 WITH RAMPS OF 0.1: covering at its middle, open past its edge, half-way down its ramp at half.
	CHECK(windmill::sailShapeOf(0.5, 0.5, 0.1) == 1.0);
	CHECK(windmill::sailShapeOf(0.0, 0.5, 0.1) == 0.0);
	CHECK(windmill::sailShapeOf(0.24, 0.5, 0.1) == 0.0);
	CHECK(windmill::sailShapeOf(0.70, 0.5, 0.1) == doctest::Approx(0.5).epsilon(1e-9));
	CHECK(windmill::sailShapeOf(0.30, 0.5, 0.1) == doctest::Approx(0.5).epsilon(1e-9));
	// EDGE 1 IS STILL kMinEdgeSeconds OF A PASS; EDGE 0 IS A RAISED COSINE ALL ACROSS.
	CHECK(windmill::edgeOf(1.0f, 0.5, 100.0) == doctest::Approx(windmill::kMinEdgeSeconds * 100.0));
	CHECK(windmill::edgeOf(0.0f, 0.5, 1.0) == doctest::Approx(0.25));

	// THE LADDER AT 120 BPM: a pass every 4, 2, 1, 1/2, 1/4, 1/8 beats is 0.5, 1, 2, 4, 8, 16 Hz.
	const double spb = 0.5;
	CHECK(windmill::rungOf(5.0, 0, 64.0, spb, false) == 3);  // 5 Hz is nearest 4 Hz
	CHECK(windmill::rungOf(6.0, 3, 64.0, spb, false) == 3);  // 0.58 octave from 4 Hz: held
	CHECK(windmill::rungOf(7.0, 3, 64.0, spb, false) == 4);  // 0.81 octave: left for 8 Hz
	CHECK(windmill::rungOf(11.0, 4, 64.0, spb, false) == 4); // 0.46 octave above 8 Hz: held
	CHECK(windmill::rungOf(100.0, 0, 5.0, spb, false) == 3); // Top 5 Hz: no rung above 4 Hz
	CHECK(windmill::rungOf(0.0, 4, 64.0, spb, false) == 0);  // no wind: the slowest
	CHECK(windmill::topRungOf(5.0, spb, false) == 3);
	CHECK(windmill::topRungOf(5.0, spb, true) == 2); // triplet rungs: 0.75, 1.5, 3, 6 Hz
	CHECK(windmill::stepBeatsOf(2, true) == doctest::Approx(2.0 / 3.0));

	// TRACK: middle C plays Top itself, an octave up twice it.
	CHECK(windmill::topHzOf(4.0f, true, 60) == doctest::Approx(16.0).epsilon(1e-12));
	CHECK(windmill::topHzOf(4.0f, true, 72) == doctest::Approx(32.0).epsilon(1e-12));
	CHECK(windmill::topHzOf(4.0f, false, 72) == doctest::Approx(16.0).epsilon(1e-12));
	CHECK(windmill::topHzOf(4.0f, true, -1) == doctest::Approx(16.0).epsilon(1e-12));
}

TEST_CASE("Windmill's rotor follows its law: a light mill in a breeze turns at the speed the law balances at") {
	windmill::Settings s = base();
	s.breeze = 1.0f;
	s.mass = -4.0f; // 62.5 ms: the turbulence (0.7 Hz) is slow beside it
	s.drag = 0.5f;
	auto e = made(s);
	runSilent(*e, 2.0);
	const double c = windmill::dragOf(s.drag);
	double worst = 0.0;
	for (int k = 0; k < 200; ++k) {
		runSilent(*e, 0.01);
		worst = std::max(worst, std::fabs(e->speedForTest() - windmill::freeSpeedOf(e->driveForTest(), c)));
	}
	CHECK(worst < 0.03);
	// NOT VACUOUS: it turns, near Top.
	CHECK(e->speedForTest() > 0.7);
}

TEST_CASE("Windmill coasts to an exact stop when the wind drops, within the friction's bound") {
	windmill::Settings s = base();
	s.breeze = 1.0f;
	s.mass = -4.0f;
	auto e = made(s);
	runSilent(*e, 1.0);
	REQUIRE(e->speedForTest() > 0.7);
	s.breeze = 0.0f;
	e->setTarget(s);
	runSilent(*e, 0.01);
	CHECK(e->speedForTest() > 0.0); // still coasting
	// FROM ABOVE 1 UNDER DRAG c AND FRICTION kStatic: t <= M / c x ln(1 + c x kMaxSpeed / kStatic).
	const double c = windmill::dragOf(s.drag);
	const double bound = windmill::massOf(s.mass) / c * std::log(1.0 + c * windmill::kMaxSpeed / windmill::kStatic);
	runSilent(*e, bound);
	CHECK(e->speedForTest() == 0.0);
}

TEST_CASE("Windmill's gust kicks the speed by Gust x kGustKick / Mass: four times as heavy, a quarter of the kick") {
	const auto kickOf = [](float massLog2) {
		windmill::Settings s = base();
		s.gust = 1.0f;
		s.mass = massLog2;
		auto e = made(s);
		runSilent(*e, 0.1);
		REQUIRE(e->speedForTest() == 0.0);
		s.trig = 1.0f;
		e->setTarget(s);
		std::vector<float> l(kTick, 0.0f);
		std::vector<float> r = l;
		e->tick();
		e->processStereo(l.data(), r.data(), kTick); // the Trig's rise: a gust queued
		CHECK(e->gustsForTest() == 1);
		e->tick(); // applied on the rotor's next sample
		return e->speedForTest();
	};
	const double light = kickOf(-1.0f); // 0.5 s
	const double heavy = kickOf(1.0f);  // 2 s
	const double kick = windmill::kGustKick / 0.5;
	CHECK(light > kick * (1.0 - windmill::kGustSpread) * 0.99);
	CHECK(light < kick * (1.0 + windmill::kGustSpread));
	// THE SAME SEED, THE SAME DRAW: exactly a quarter, less the friction of one tick.
	CHECK(heavy * 4.0 == doctest::Approx(light).epsilon(2e-3));
}

TEST_CASE("Windmill's brake stops the mill within Mass / kBrake") {
	windmill::Settings s = base();
	s.breeze = 1.0f;
	s.mass = -1.0f;
	auto e = made(s);
	runSilent(*e, 4.0);
	REQUIRE(e->speedForTest() > 0.7);
	s.brake = true;
	e->setTarget(s);
	runSilent(*e, 0.02);
	CHECK(e->speedForTest() > 0.0);
	runSilent(*e, windmill::massOf(s.mass) / windmill::kBrake);
	CHECK(e->speedForTest() == 0.0);
}

TEST_CASE("Windmill cuts the sound by the very curve its tick publishes: every sample is x (1 - Cut x (1 - Chop))") {
	windmill::Settings s = base();
	s.breeze = 0.5f;
	s.cut = 0.8f;
	s.edge = 0.6f;
	auto e = made(s);
	double worst = 0.0;
	float lowest = 1.0f;
	std::array<float, kTick> chop {};
	for (int block = 0; block < 400; ++block) {
		e->tick();
		REQUIRE(e->renderWindow(static_cast<size_t>(windmill::Out::Chop), chop.data()));
		CHECK(e->output(static_cast<size_t>(windmill::Out::Chop)) == chop[kTick - 1]);
		std::vector<float> l(kTick, 0.5f);
		std::vector<float> r = l;
		e->processStereo(l.data(), r.data(), kTick);
		for (int i = 0; i < kTick; ++i) {
			const double want = 0.5 * (1.0 - 0.8 * (1.0 - static_cast<double>(chop[static_cast<size_t>(i)])));
			worst = std::max({ worst, std::fabs(l[static_cast<size_t>(i)] - want), std::fabs(r[static_cast<size_t>(i)] - want) });
			lowest = std::min(lowest, chop[static_cast<size_t>(i)]);
		}
	}
	CHECK(worst < 1e-6);
	// NOT VACUOUS: the sails closed (Chop reached 0, the sound down to 1 - Cut) and opened again.
	CHECK(lowest == 0.0f);
}

TEST_CASE("Windmill's Spin and Speed outputs are the rotor's own: sin(2 pi pass phase) and its speed over Top, to 1") {
	windmill::Settings s = base();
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
		REQUIRE(e->pendingForTest() == kTick); // the head is the window's last sample
		REQUIRE(e->renderWindow(static_cast<size_t>(windmill::Out::Spin), spin.data()));
		REQUIRE(e->renderWindow(static_cast<size_t>(windmill::Out::Speed), speed.data()));
		CHECK(spin[kTick - 1] == doctest::Approx(std::sin(2.0 * kPi * e->passPhaseForTest())).epsilon(1e-5));
		CHECK(speed[kTick - 1] == doctest::Approx(std::min(1.0, e->speedForTest())).epsilon(1e-6));
		over = over || e->speedForTest() > 1.0;
		e->processStereo(l.data(), r.data(), kTick);
	}
	CHECK(over); // the gusts pushed it past Top, where Speed holds at 1
}

TEST_CASE("Windmill's governor at its top locks every pass onto the grid's lines: a pass a beat at Rate 1/4") {
	windmill::Settings s = base();
	s.breeze = 0.3f;
	s.governor = 1.0f;
	s.rate = 12; // 1/4
	s.top = 4.0f;
	auto e = made(s);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	clock.playing = true;
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	double worstPhase = 0.0;
	for (int block = 0; block < 6000; ++block) {
		clock.songPositionBeats = 17.25 + block * kTick / (0.5 * kSampleRate);
		e->setTransportClock(clock);
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
		if (block > 4500) {
			const double beats = e->beatsHeadForTest();
			worstPhase = std::max(worstPhase, std::fabs(wrapHalf(beats - std::floor(beats) - e->passPhaseForTest())));
		}
	}
	CHECK(e->lastPassHzForTest() == doctest::Approx(2.0).epsilon(0.01));
	CHECK(worstPhase < 0.01);
}

TEST_CASE("Windmill's governor with the transport stopped keeps its own count: still a pass a beat, not held to the stopped place") {
	windmill::Settings s = base();
	s.breeze = 0.3f;
	s.governor = 1.0f;
	s.rate = 12; // 1/4
	auto e = made(s);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	clock.playing = false;
	clock.songPositionBeats = 33.0; // where it stopped
	std::vector<float> l(kTick, 0.0f);
	std::vector<float> r = l;
	for (int block = 0; block < 6000; ++block) {
		e->setTransportClock(clock);
		e->tick();
		e->processStereo(l.data(), r.data(), kTick);
	}
	CHECK(e->lastPassHzForTest() == doctest::Approx(2.0).epsilon(0.01));
	// ITS OWN COUNT, from its start: 6000 ticks of 64 samples at 120 BPM, the stopped place never taken.
	CHECK(e->beatsHeadForTest() == doctest::Approx(6000.0 * kTick / (0.5 * kSampleRate)).epsilon(1e-9));
}

TEST_CASE("Windmill's Steps: the governor holds the rung of the ladder the wind would spin it to, and climbs with it") {
	windmill::Settings s = base();
	s.governor = 1.0f;
	s.steps = true;
	s.drag = 1.0f; // the free speed is the wind less the friction
	s.top = 6.0f;  // 64 Hz
	s.mass = -3.0f;
	s.breeze = 0.1f; // 4.2 .. 6.1 Hz free: rung 3 (4 Hz)
	auto e = made(s);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	e->setTransportClock(clock);
	runSilent(*e, 3.0);
	CHECK(e->rungForTest() == 3);
	CHECK(e->lastPassHzForTest() == doctest::Approx(4.0).epsilon(0.02));
	s.breeze = 0.4f; // 20 .. 28 Hz free: rung 5 (16 Hz), the highest under Top
	e->setTarget(s);
	runSilent(*e, 3.0);
	CHECK(e->rungForTest() == 5);
	CHECK(e->lastPassHzForTest() == doctest::Approx(16.0).epsilon(0.02));
	s.triplet = true; // its rungs x 3/2: 24 Hz, inside Top
	e->setTarget(s);
	runSilent(*e, 3.0);
	CHECK(e->rungForTest() == 5);
	CHECK(e->lastPassHzForTest() == doctest::Approx(24.0).epsilon(0.02));
}

TEST_CASE("Windmill's Filter shade: an open sail is the sound itself, exactly, and a covering one darkens it") {
	windmill::Settings s = base();
	s.breeze = 0.4f;
	s.cut = 1.0f;
	s.reso = 0.5f;
	s.shade = static_cast<int>(windmill::Shade::Filter);
	auto e = made(s);
	size_t open = 0;
	size_t openExact = 0;
	size_t closed = 0;
	size_t closedDiffer = 0;
	std::array<float, kTick> chop {};
	size_t at = 0;
	for (int block = 0; block < 300; ++block) {
		e->tick();
		REQUIRE(e->renderWindow(static_cast<size_t>(windmill::Out::Chop), chop.data()));
		std::vector<float> in(kTick);
		for (int i = 0; i < kTick; ++i) {
			in[static_cast<size_t>(i)] = static_cast<float>(0.5 * std::sin(2.0 * kPi * 3000.0 * static_cast<double>(at + static_cast<size_t>(i)) / kSampleRate));
		}
		std::vector<float> l = in;
		std::vector<float> r = in;
		e->processStereo(l.data(), r.data(), kTick);
		for (size_t i = 0; i < static_cast<size_t>(kTick); ++i) {
			if (chop[i] == 1.0f) {
				++open;
				openExact += l[i] == in[i] ? 1 : 0;
			}
			else if (chop[i] < 0.2f) {
				++closed;
				closedDiffer += std::fabs(l[i] - in[i]) > 0.05f ? 1 : 0;
			}
		}
		at += kTick;
	}
	CHECK(open > 1000);
	CHECK(openExact == open);
	CHECK(closed > 1000);
	CHECK(closedDiffer > closed / 2);
}

TEST_CASE("Windmill's Doppler delays both ears by Doppler x kDopplerSeconds x (1 - cos(2 pi turn)) / 2") {
	windmill::Settings s = base();
	s.breeze = 0.6f;
	s.cut = 0.0f;
	s.doppler = 1.0f;
	s.top = 3.0f; // 8 passes a second, 2 turns of 4 sails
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
			const double want = windmill::kDopplerSeconds * kSampleRate * 0.5 * (1.0 - std::cos(2.0 * kPi * e->lastTurnForTest()));
			worst = std::max(worst, std::fabs(measured - want));
			deepest = std::max(deepest, measured);
		}
	}
	CHECK(worst < 0.1);
	CHECK(deepest > 0.9 * windmill::kDopplerSeconds * kSampleRate);
}

TEST_CASE("Windmill's creak knocks once per gear tooth while it turns slowly in the sound's wind") {
	windmill::Settings s = base();
	s.breeze = 0.1f; // slow: under kCreakTop
	s.top = 4.0f;
	s.creak = 1.0f;
	s.cut = 0.0f;
	auto e = made(s);
	int teeth = 0;
	int last = -1;
	uint64_t clicksBefore = 0;
	for (int n = 0; n < 4 * 48000; ++n) {
		float l = static_cast<float>(0.3 * std::sin(2.0 * kPi * 200.0 * n / kSampleRate));
		float r = l;
		if (n % kTick == 0) {
			e->tick();
		}
		e->processStereo(&l, &r, 1);
		const int tooth = static_cast<int>(e->lastTurnForTest() * windmill::kCreakTeeth) % windmill::kCreakTeeth;
		if (n == 4800) {
			REQUIRE(e->lastSpeedForTest() > windmill::kStillSpeed);
			REQUIRE(e->lastSpeedForTest() < windmill::kCreakTop);
			clicksBefore = e->clicksForTest();
		}
		if (n > 4800 && tooth != last) {
			++teeth;
		}
		last = tooth;
	}
	CHECK(teeth > 10);
	CHECK(e->clicksForTest() - clicksBefore == static_cast<uint64_t>(teeth));
}

TEST_CASE("Windmill's feeds: every hit, every note is one gust; Track moves Top with the note") {
	SUBCASE("hits") {
		windmill::Settings s = base();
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
		CHECK(e->speedForTest() > 0.0);
	}
	SUBCASE("notes and Track") {
		windmill::Settings s = base();
		s.feedNotes = true;
		s.track = true;
		s.top = 4.0f;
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
		REQUIRE(cap.values.size() == static_cast<size_t>(windmill::Reading::kCount));
		CHECK(cap.values[static_cast<size_t>(windmill::Reading::TopHz)] == doctest::Approx(32.0));
	}
}

TEST_CASE("Windmill's mono road is the stereo road's left, to the bit") {
	windmill::Settings s = base();
	s.breeze = 0.5f;
	s.circle = 0.7f;
	s.doppler = 0.5f;
	s.whoosh = 0.5f;
	s.shade = static_cast<int>(windmill::Shade::Filter);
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

TEST_CASE("Windmill's tail: when the sound stops the output reaches exact silence, the sails still turning") {
	windmill::Settings s = base();
	s.breeze = 0.3f;
	s.circle = 0.6f;
	s.doppler = 0.6f;
	s.whoosh = 1.0f;
	s.creak = 1.0f;
	s.shade = static_cast<int>(windmill::Shade::Filter);
	s.reso = 1.0f;
	s.hpWet = 7.0f;
	s.subThru = true;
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
	CHECK(last > static_cast<size_t>(kSampleRate)); // it sounded past the input's end (the whoosh, the knock, the line)
	CHECK(last < static_cast<size_t>(kSampleRate * 2.0)); // the own sounds end as the follower passes -60 dBFS
	CHECK_FALSE(e->holdsTail());
	CHECK(e->speedForTest() > 0.0);
}

TEST_CASE("Windmill without a tick advances its own rotor, and with one never computes a sample twice") {
	windmill::Settings s = base();
	s.breeze = 0.5f;
	auto e = made(s);
	std::vector<float> l(1000, 0.25f);
	std::vector<float> r = l;
	e->processStereo(l.data(), r.data(), 1000);
	CHECK(e->speedForTest() > 0.0);
	const uint64_t before = e->advancedForTest();
	const int pending = e->pendingForTest();
	CHECK(before == 1000 + static_cast<uint64_t>(pending));
	// TICKED, EVERY SAMPLE IS COMPUTED ONCE: a tick tops the ring up to a window, the sound reads it down.
	for (int k = 0; k < 100; ++k) {
		e->tick();
		std::vector<float> bl(kTick, 0.25f);
		std::vector<float> br = bl;
		e->processStereo(bl.data(), br.data(), kTick);
	}
	CHECK(e->advancedForTest() == 1000 + 100 * kTick + static_cast<uint64_t>(e->pendingForTest()));
	// AND NEVER RUNS AHEAD OF THE WINDOW: read down to nothing after each tick's samples.
	CHECK(e->pendingForTest() == 0);
}

TEST_CASE("every control's row is its own: Windmill's keys, by Param") {
	const std::vector<std::pair<windmill::Param, std::string>> keys {
		{ windmill::Param::Enabled, "windmill_enabled" },   { windmill::Param::FeedHits, "windmill_hits" },
		{ windmill::Param::FeedClock, "windmill_clock" },   { windmill::Param::FeedNotes, "windmill_notes" },
		{ windmill::Param::Rate, "windmill_rate" },         { windmill::Param::Poisson, "windmill_poisson" },
		{ windmill::Param::Trig, "windmill_trig" },         { windmill::Param::Wind, "windmill_wind" },
		{ windmill::Param::Gust, "windmill_gust" },         { windmill::Param::Breeze, "windmill_breeze" },
		{ windmill::Param::Mass, "windmill_mass" },         { windmill::Param::Drag, "windmill_drag" },
		{ windmill::Param::Top, "windmill_top" },           { windmill::Param::Track, "windmill_track" },
		{ windmill::Param::Governor, "windmill_governor" }, { windmill::Param::Steps, "windmill_steps" },
		{ windmill::Param::Triplet, "windmill_triplet" },   { windmill::Param::Brake, "windmill_brake" },
		{ windmill::Param::Sails, "windmill_sails" },       { windmill::Param::Cut, "windmill_cut" },
		{ windmill::Param::Width, "windmill_width" },       { windmill::Param::Edge, "windmill_edge" },
		{ windmill::Param::Shade, "windmill_shade" },       { windmill::Param::Reso, "windmill_reso" },
		{ windmill::Param::Circle, "windmill_circle" },     { windmill::Param::Doppler, "windmill_doppler" },
		{ windmill::Param::Whoosh, "windmill_whoosh" },     { windmill::Param::Creak, "windmill_creak" },
		{ windmill::Param::HpWet, "windmill_hp_wet" },      { windmill::Param::SubThru, "windmill_sub_thru" },
		{ windmill::Param::Mix, "windmill_mix" },           { windmill::Param::Dub, "windmill_dub" },
		{ windmill::Param::Seed, "windmill_seed" },
	};
	REQUIRE(keys.size() == static_cast<size_t>(windmill::Param::kCount));
	for (const auto& [p, key] : keys) {
		CHECK(std::string(windmill::kParamDescs[static_cast<size_t>(p)].key) == key);
	}
	// AND THE ROW ROUND-TRIPS A STATE THAT IS NOTHING LIKE THE DEFAULT.
	windmill::State st;
	st.settings.feedNotes = true;
	st.settings.rate = 15;
	st.settings.mass = 1.5f;
	st.settings.steps = false;
	st.settings.triplet = true;
	st.settings.sails = 7;
	st.settings.shade = 1;
	st.settings.reso = 0.9f;
	st.settings.dub = true;
	st.settings.seed = 42;
	const windmill::Row row = windmill::rowOf(st);
	CHECK(windmill::stateOf(row, row.size()) == st);
}
