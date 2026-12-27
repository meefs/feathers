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
#include "device/tick_window.h"

#include "fx/busutil/busutil_types.h"
#include "fx/pinwheel/pinwheel.h"
#include "fx/pinwheel/pinwheel_lanes.h"
#include "fx/pinwheel/pinwheel_types.h"
#include "plugin/device_registry.h"
#include "rack/inner_chain.h"
#include "rack/rack_bridge.h"
#include "rack/rack_state.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <new>
#include <string>
#include <string_view>
#include <vector>

// PINWHEEL's POST-FX LANE — SKLITTER's Post FX, held as COMP holds its lane (`rack::LazyLane`): none until asked for, the
// sound itself through an empty one, a device in it heard on the whole output by value, its body saved with the patch,
// its tail keeping the device awake, and the mono road through it too.

namespace pw = feathers::fx::pinwheel;
namespace device = feathers::device;

namespace {

constexpr double kSampleRate = 48000.0;

/// A PINWHEEL AS A HOST HOLDS ONE — the container adopted with the host's catalogue, so its lane can hold devices
/// (`test_fx_comp.cpp`'s `Held`).
struct Held {
	const device::AudioOps& audio = *pw::kDescriptor.audio;
	const device::ContainerOps& container = *pw::kDescriptor.container;
	void* mem = nullptr;
	pw::Row row {};

	explicit Held(const pw::Settings& s) {
		mem = ::operator new(audio.stateBytes, std::align_val_t { audio.stateAlign });
		audio.construct(mem);
		container.adopt(mem, feathers::hostCatalogue());
		audio.prepare(mem, kSampleRate, 4096);
		pw::State st;
		st.settings = s;
		row = pw::rowOf(st);
		audio.setFields(mem, row.data(), row.size());
	}
	~Held() {
		audio.destruct(mem);
		::operator delete(mem, std::align_val_t { audio.stateAlign });
	}
	Held(const Held&) = delete;
	Held& operator=(const Held&) = delete;

	feathers::rack::RackBridge& lane() const {
		feathers::rack::InnerChain* chain = pw::ensurePostLane(mem);
		REQUIRE(chain != nullptr);
		REQUIRE(chain->bridge() != nullptr);
		return *chain->bridge();
	}
	feathers::DeviceInstanceId add(const char* tag) const {
		const feathers::DeviceInstanceId id = lane().addDevice(tag);
		REQUIRE(id != feathers::kNoInstance);
		return id;
	}
	void render(std::vector<float>& l, std::vector<float>& r, int block = 256) const {
		for (size_t at = 0; at < l.size(); at += static_cast<size_t>(block)) {
			const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), l.size() - at));
			audio.processStereo(mem, l.data() + at, r.data() + at, n);
		}
	}
	void renderMono(std::vector<float>& m, int block = 256) const {
		for (size_t at = 0; at < m.size(); at += static_cast<size_t>(block)) {
			const int n = static_cast<int>(std::min<size_t>(static_cast<size_t>(block), m.size() - at));
			audio.processMono(mem, m.data() + at, n);
		}
	}
};

size_t controlNamed(const device::Descriptor& desc, std::string_view name) {
	for (size_t i = 0; i < desc.params.size(); ++i) {
		if (name == desc.params[i].name) {
			return i;
		}
	}
	FAIL("no control named " << name);
	return 0;
}

/// A SOUND THAT MOVES THE PINWHEEL: a 220 Hz tone, louder and quieter.
std::vector<float> phrase(size_t n) {
	std::vector<float> v(n);
	for (size_t i = 0; i < n; ++i) {
		const double t = static_cast<double>(i) / kSampleRate;
		v[i] = static_cast<float>((0.2 + 0.25 * std::sin(2.0 * 3.14159265358979 * 1.5 * t)) * std::sin(2.0 * 3.14159265358979 * 220.0 * t));
	}
	return v;
}

/// THE SETTINGS: the defaults, a gate chopping on rotor 1 in a breeze, half wet.
pw::Settings settings() {
	pw::Settings s;
	s.breeze = 0.4f;
	return s;
}

/// A LANE's FIRST BLOCKS: the bridge's add reaches the inner engine at the lane's next drain, inside a block.
void settle(const Held& h) {
	std::vector<float> l(1024, 0.0f), r(1024, 0.0f);
	h.render(l, r);
}

} // namespace

TEST_CASE("Pinwheel's Post-FX lane: none until asked for; built and empty, the sound is the device's own, to the bit") {
	const std::vector<float> in = phrase(48000);
	Held plain(settings());
	CHECK(pw::postLaneOf(plain.mem) == nullptr);
	Held built(settings());
	(void)built.lane(); // built, holding nothing
	REQUIRE(pw::postLaneOf(built.mem) != nullptr);
	std::vector<float> pl = in, pr = in, bl = in, br = in;
	plain.render(pl, pr);
	built.render(bl, br);
	CHECK(std::memcmp(pl.data(), bl.data(), pl.size() * sizeof(float)) == 0);
	CHECK(std::memcmp(pr.data(), br.data(), pr.size() * sizeof(float)) == 0);
	CHECK(pl != in); // the pinwheel did act
}

TEST_CASE("Pinwheel's Post-FX lane runs on the whole output: a Bus Utility at -X dB in it scales the device's output by its gain, sample for sample") {
	const std::vector<float> in = phrase(48000);
	Held plain(settings());
	Held dev(settings());
	const auto util = dev.add(feathers::fx::busutil::kDescriptor.traits.tag);
	dev.lane().setField(util, controlNamed(feathers::fx::busutil::kDescriptor, "Bus Gain"), 0.3f);
	settle(dev);
	settle(plain);
	const double g = feathers::fx::busutil::faderGain(0.3f);
	REQUIRE(g < 0.9);
	std::vector<float> pl = in, pr = in, dl = in, dr = in;
	plain.render(pl, pr);
	dev.render(dl, dr);
	double worst = 0.0;
	double peak = 0.0;
	for (size_t i = 24000; i < in.size(); ++i) { // past the gain's own smoothing
		worst = std::max(worst, std::fabs(static_cast<double>(dl[i]) - g * static_cast<double>(pl[i])));
		peak = std::max(peak, std::fabs(static_cast<double>(pl[i])));
	}
	CHECK(peak > 0.05);
	CHECK(worst < 1e-4 * peak);
	CHECK(pw::postLaneOf(dev.mem)->engine().chainLength(0) == 1);
}

TEST_CASE("Pinwheel's Post-FX lane is saved with the patch: a fresh instance loading the body builds the lane with its device") {
	std::vector<uint8_t> body;
	{
		Held dev(settings());
		(void)dev.add(feathers::fx::busutil::kDescriptor.traits.tag);
		settle(dev);
		const device::ByteSink sink { &body, [](void* ctx, const uint8_t* d, size_t n) {
			                             auto* out = static_cast<std::vector<uint8_t>*>(ctx);
			                             out->insert(out->end(), d, d + n);
		                             } };
		REQUIRE(dev.container.saveState(dev.mem, sink));
	}
	REQUIRE_FALSE(body.empty());
	Held fresh(settings());
	CHECK(pw::postLaneOf(fresh.mem) == nullptr);
	REQUIRE(fresh.container.loadState(fresh.mem, body.data(), body.size()));
	REQUIRE(pw::postLaneOf(fresh.mem) != nullptr);
	settle(fresh);
	CHECK(pw::postLaneOf(fresh.mem)->engine().chainLength(0) == 1);
	// AND A BODY WITH AN EMPTY LANE LEAVES A FRESH ONE UNBUILT (a Pinwheel that never used it pays nothing).
	std::vector<uint8_t> none;
	{
		Held dev(settings());
		const device::ByteSink sink { &none, [](void* ctx, const uint8_t* d, size_t n) {
			                             auto* out = static_cast<std::vector<uint8_t>*>(ctx);
			                             out->insert(out->end(), d, d + n);
		                             } };
		REQUIRE(dev.container.saveState(dev.mem, sink));
	}
	Held other(settings());
	REQUIRE(other.container.loadState(other.mem, none.data(), none.size()));
	CHECK(pw::postLaneOf(other.mem) == nullptr);
}

TEST_CASE("Pinwheel's Post-FX lane's tail keeps the device awake until the output is exactly silent") {
	// NO BREEZE: nothing else can turn the rotors, so only the lane's tail keeps the device awake (a Breeze would, by design).
	pw::Settings s = settings();
	s.breeze = 0.0f;
	Held dev(s);
	(void)dev.add("FVERB");
	settle(dev);
	std::vector<float> l(256), r(256);
	bool sounded = false;
	bool woke = false;
	bool fell = false;
	for (int block = 0; block < 48000 * 60 / 256 && !fell; ++block) {
		std::fill(l.begin(), l.end(), 0.0f);
		std::fill(r.begin(), r.end(), 0.0f);
		if (block < 20) {
			l[0] = r[0] = 0.5f;
		}
		dev.audio.processStereo(dev.mem, l.data(), r.data(), 256);
		bool silent = true;
		for (size_t i = 0; i < 256; ++i) {
			silent = silent && l[i] == 0.0f && r[i] == 0.0f;
			sounded = sounded || (block > 40 && l[i] != 0.0f);
		}
		const bool holds = dev.audio.holdsTail(dev.mem);
		woke = woke || (block > 40 && holds);
		if (!silent) {
			CHECK(holds); // sound still coming: awake
		}
		fell = block > 40 && !holds && silent;
	}
	CHECK(sounded); // the reverb's tail, past the input
	CHECK(woke);
	CHECK(fell); // and it let go once the output was silent
}

TEST_CASE("Pinwheel's mono road runs through the Post-FX lane too: the stereo road's left, to the bit") {
	const std::vector<float> in = phrase(24000);
	Held a(settings());
	Held b(settings());
	for (const Held* h : { &a, &b }) {
		const auto util = h->add(feathers::fx::busutil::kDescriptor.traits.tag);
		h->lane().setField(util, controlNamed(feathers::fx::busutil::kDescriptor, "Bus Gain"), 0.3f);
		settle(*h);
	}
	std::vector<float> l = in, r = in, m = in;
	a.render(l, r);
	b.renderMono(m);
	CHECK(std::memcmp(l.data(), m.data(), l.size() * sizeof(float)) == 0);
	Held plain(settings());
	settle(plain);
	std::vector<float> p = in;
	plain.renderMono(p);
	CHECK(p != m); // the lane did act on the mono road
}

TEST_CASE("Pinwheel's retired Filter Env: a patch that holds it loads every other value, the Env dropped with its reason and never reused") {
	using Kind = feathers::rack::LoadReport::Kind;
	namespace pw = feathers::fx::pinwheel;
	const feathers::device::Descriptor& d = pw::kDescriptor;
	// A PATCH FROM BEFORE: every control at a value off its default, and the Env at +3 octaves.
	std::vector<float> saved(d.params.size());
	for (size_t i = 0; i < d.params.size(); ++i) {
		const feathers::device::ParamDesc& p = d.params[i];
		saved[i] = static_cast<float>(p.stepped ? p.max : p.min + 0.37 * (p.max - p.min));
	}
	feathers::rack::RackPatch::Device dev;
	feathers::rack::valuesOfRow(d, saved, saved.size(), &dev);
	dev.values.push_back(feathers::rack::RackPatch::Value::of("pinwheel_filter_env", 3.0f));
	std::vector<float> row(d.params.size() + d.traits.extraState);
	feathers::rack::LoadReport report;
	feathers::rack::RackPatch::Device carried;
	(void)feathers::rack::rowOfValues(d, dev, row, &report, "Pinwheel", &carried);
	CHECK(report.countOf(Kind::KeyRetired) == 1);
	CHECK(report.firstOf(Kind::KeyRetired).what == "pinwheel_filter_env");
	CHECK(report.firstOf(Kind::KeyRetired).why.find("Env") != std::string::npos);
	CHECK(report.countOf(Kind::KeyUnknown) == 0);
	CHECK(carried.values.empty()); // dropped, not carried to a later save
	bool same = true;
	for (size_t i = 0; i < d.params.size(); ++i) {
		if (row[i] != saved[i]) {
			MESSAGE(std::string(d.params[i].key) << " saved " << saved[i] << " loaded " << row[i]);
		}
		same = same && row[i] == saved[i];
	}
	CHECK(same); // every control the patch held lands where it was
	for (const feathers::device::ParamDesc& p : d.params) {
		CHECK(std::string_view(p.key) != "pinwheel_filter_env"); // the key is never reused
	}
}

TEST_CASE("Pinwheel's retired Crown Ratio: a patch holding the old Choice loads cleanly, the Ratio reported retired with its reason, the new Num and Den at their defaults") {
	using Kind = feathers::rack::LoadReport::Kind;
	namespace pw = feathers::fx::pinwheel;
	const feathers::device::Descriptor& d = pw::kDescriptor;
	// A PATCH FROM BEFORE N : D: the old Ratio at "3" (stored by label), and neither of the new keys.
	std::vector<float> saved(d.params.size());
	for (size_t i = 0; i < d.params.size(); ++i) {
		saved[i] = static_cast<float>(d.params[i].def);
	}
	feathers::rack::RackPatch::Device dev;
	feathers::rack::valuesOfRow(d, saved, saved.size(), &dev);
	std::erase_if(dev.values, [](const feathers::rack::RackPatch::Value& v) {
		return v.key == "pinwheel_crown_num" || v.key == "pinwheel_crown_den";
	});
	dev.values.push_back(feathers::rack::RackPatch::Value::of("pinwheel_crown_ratio", 5.0f));
	std::vector<float> row(d.params.size() + d.traits.extraState);
	feathers::rack::LoadReport report;
	feathers::rack::RackPatch::Device carried;
	(void)feathers::rack::rowOfValues(d, dev, row, &report, "Pinwheel", &carried);
	CHECK(report.countOf(Kind::KeyRetired) == 1);
	CHECK(report.firstOf(Kind::KeyRetired).what == "pinwheel_crown_ratio");
	CHECK(report.firstOf(Kind::KeyRetired).why.find("numerator/denominator") != std::string::npos);
	CHECK(report.countOf(Kind::KeyUnknown) == 0);
	CHECK(carried.values.empty());
	CHECK(row[static_cast<size_t>(pw::Param::CrownNum)] == 1.0f);
	CHECK(row[static_cast<size_t>(pw::Param::CrownDen)] == 1.0f);
	for (const feathers::device::ParamDesc& p : d.params) {
		CHECK(std::string_view(p.key) != "pinwheel_crown_ratio"); // never reused
	}
}

TEST_CASE("Pinwheel Off: the device passes the sound itself, bit for bit, and its Post-FX lane still runs on it") {
	const std::vector<float> in = phrase(48000);
	pw::Settings s = settings();
	s.enabled = false;
	// NO LANE: through the device's own audio road, the sound itself.
	Held bare(s);
	std::vector<float> bl = in, br = in;
	bare.render(bl, br);
	CHECK(std::memcmp(bl.data(), in.data(), in.size() * sizeof(float)) == 0);
	CHECK(std::memcmp(br.data(), in.data(), in.size() * sizeof(float)) == 0);
	CHECK_FALSE(bare.audio.holdsTail(bare.mem));
	// A LANE WITH A GAIN IN IT: Off, the lane runs on the dry sound, so the output is the gain times the input.
	Held dev(s);
	const auto util = dev.add(feathers::fx::busutil::kDescriptor.traits.tag);
	dev.lane().setField(util, controlNamed(feathers::fx::busutil::kDescriptor, "Bus Gain"), 0.3f);
	settle(dev);
	const double g = feathers::fx::busutil::faderGain(0.3f);
	REQUIRE(g < 0.9);
	std::vector<float> dl = in, dr = in;
	dev.render(dl, dr);
	double worst = 0.0, peak = 0.0;
	for (size_t i = 24000; i < in.size(); ++i) {
		worst = std::max(worst, std::fabs(static_cast<double>(dl[i]) - g * static_cast<double>(in[i])));
		peak = std::max(peak, std::fabs(static_cast<double>(in[i])));
	}
	CHECK(peak > 0.05);
	CHECK(worst < 1e-4 * peak);
}

namespace {

/// A BARE ENGINE BESIDE THE HELD ONE: the same settings, as the ops read them from the row, prepared alike.
std::unique_ptr<pw::Pinwheel> twinOf(const pw::Settings& s) {
	pw::State st;
	st.settings = s;
	const pw::Row row = pw::rowOf(st);
	auto e = std::make_unique<pw::Pinwheel>();
	e->setTarget(pw::stateOf(row, row.size()).settings);
	e->prepare(kSampleRate);
	return e;
}

/// THE LANE's SOURCE n's CELL, AS ITS OWN READING (a bipolar cell stores 2v - 1's inverse, (v + 1) / 2).
float coreReading(const Held& h, size_t n) {
	const feathers::rack::RackEngine& inner = pw::postLaneOf(h.mem)->engine();
	return inner.macroBipolar(n) ? 2.0f * inner.macro(n) - 1.0f : inner.macro(n);
}

} // namespace

TEST_CASE("Pinwheel's six outputs reach its own Post-FX lane per sample: a route from Rotor 1 moves a Bus Utility's gain along the rotor's own curve, sample by sample") {
	using feathers::backplane::Destination;
	using feathers::backplane::Source;
	namespace bu = feathers::fx::busutil;
	const size_t gain = static_cast<size_t>(bu::Param::Gain);
	const feathers::device::ParamDesc& pd = bu::kDescriptor.params[gain];
	const double span = feathers::device::routeSpanOf(pd);
	constexpr float kAmount = 0.8f;
	// TWO HOST BLOCK SIZES: 64 (each call one whole lane tick) and 100 (calls that end and begin mid-tick).
	for (const int host : { 64, 100 }) {
		CAPTURE(host);
		const pw::Settings s = settings();
		Held dev(s);
		const auto util = dev.add(bu::kTraits.tag);
		dev.lane().setField(util, gain, 0.0f);
		dev.lane().setRouteAmount(Source::core(static_cast<size_t>(pw::Out::Rotor1)), Destination::control(util, gain), kAmount);
		auto twin = twinOf(s);
		const auto& inner = [&]() -> const feathers::rack::RackEngine& { return pw::postLaneOf(dev.mem)->engine(); };
		const float base = 0.0f;
		const std::vector<float> in = phrase(96000);
		// THE TWIN TAKES THE SAME PIECES (cut where a lane tick begins) and reads its look-ahead where the held one does, so
		// its rotors are computed on the same schedule; each sample's window is then the one that sample's sound used.
		int phase = 0;
		int ticksChecked = 0, moving = 0;
		double worst = 0.0, worstCell = 0.0, worstSpin = 0.0;
		std::array<float, feathers::device::kTickWindow> scratch {};
		for (size_t at = 0; at + static_cast<size_t>(host) <= in.size(); at += static_cast<size_t>(host)) {
			std::vector<float> l(in.begin() + static_cast<long>(at), in.begin() + static_cast<long>(at) + host), r = l;
			dev.audio.processStereo(dev.mem, l.data(), r.data(), host);
			for (int done = 0; done < host;) {
				const int n = std::min(host - done, feathers::device::kTickWindow - phase);
				for (size_t o = 0; o < static_cast<size_t>(pw::Out::kCount); ++o) {
					twin->sourceWindow(o, phase, scratch.data()); // the same look-ahead schedule
				}
				std::array<float, feathers::device::kTickWindow> rotor {};
				double lastTurn = 0.0;
				for (int k = 0; k < n; ++k) {
					float tl = in[at + static_cast<size_t>(done + k)], tr = tl;
					twin->processStereo(&tl, &tr, 1);
					rotor[static_cast<size_t>(phase + k)] = static_cast<float>(twin->lastShapeForTest(0));
					lastTurn = twin->lastTurnForTest();
				}
				const int from = phase;
				phase = (phase + n) % feathers::device::kTickWindow;
				done += n;
				if (done < host || at < 24000) {
					continue; // only the piece that ends the call can be read back: the lane's window is the latest piece's
				}
				// THE GAIN's PER-SAMPLE WINDOW IN THE LANE, over the samples this piece ran, against the route law restated.
				const float* w = inner().controlWindowForTest(0, gain);
				REQUIRE(w != nullptr);
				bool anyMove = false;
				for (int k = from; k < from + n; ++k) {
					const double offset = static_cast<double>(kAmount) * static_cast<double>(rotor[static_cast<size_t>(k)]) * span;
					const float want = offset != 0.0 ? static_cast<float>(feathers::device::withRouteOffset(pd, static_cast<double>(base), offset)) : base;
					const float got = feathers::device::tickWindowFlat(w) ? inner().resolvedFieldForTest(0, gain) : w[k];
					worst = std::max(worst, std::fabs(static_cast<double>(got) - want));
					anyMove = anyMove || rotor[static_cast<size_t>(k)] != rotor[static_cast<size_t>(from)];
				}
				moving += anyMove && !feathers::device::tickWindowFlat(w) ? 1 : 0;
				// AT A TICK's END, THE CELL IS ITS LAST SAMPLE; AND SPIN, BIPOLAR, ARRIVES AS ITSELF.
				if (phase == 0) {
					worstCell = std::max(worstCell, std::fabs(static_cast<double>(coreReading(dev, 0)) - rotor[63]));
					worstSpin = std::max(worstSpin, std::fabs(static_cast<double>(coreReading(dev, static_cast<size_t>(pw::Out::Spin)))
					                                          - std::sin(2.0 * 3.14159265358979323846 * lastTurn)));
				}
				++ticksChecked;
			}
		}
		CHECK(ticksChecked > 500);
		CHECK(moving > 50); // not vacuous: the gain really moves within a tick, along the rotor's curve
		CHECK(worst < 1e-6);
		CHECK(worstCell < 1e-6);
		CHECK(worstSpin < 1e-5);
		for (size_t n = 0; n < static_cast<size_t>(pw::Out::kCount); ++n) {
			CAPTURE(n);
			CHECK(inner().macroBipolar(n) == pw::kOutputs[n].bipolar);
			CHECK(inner().macroWindowed(n));
		}
	}
}

TEST_CASE("Pinwheel Off: its lane's core sources read the outputs' rest (0, Spin at its centre) and lie flat, as the outer graph's do") {
	using feathers::backplane::Destination;
	using feathers::backplane::Source;
	pw::Settings s = settings();
	Held dev(s);
	const auto util = dev.add(feathers::fx::busutil::kDescriptor.traits.tag);
	const size_t gain = controlNamed(feathers::fx::busutil::kDescriptor, "Bus Gain");
	dev.lane().setField(util, gain, 0.25f);
	dev.lane().setRouteAmount(Source::core(static_cast<size_t>(pw::Out::Rotor1)), Destination::control(util, gain), 1.0f);
	std::vector<float> l = phrase(48000), r = l;
	dev.render(l, r, 512);
	// SWITCHED OFF: the six at rest at the next block, the gain back at its base.
	s.enabled = false;
	pw::State st;
	st.settings = s;
	const pw::Row row = pw::rowOf(st);
	dev.audio.setFields(dev.mem, row.data(), row.size());
	std::vector<float> l2 = phrase(4096), r2 = l2;
	dev.render(l2, r2, 512);
	for (size_t n = 0; n < static_cast<size_t>(pw::Out::kCount); ++n) {
		CAPTURE(n);
		CHECK(coreReading(dev, n) == 0.0f);
		const float* w = pw::postLaneOf(dev.mem)->engine().macroWindowForTest(n);
		REQUIRE(w != nullptr);
		CHECK(feathers::device::tickWindowFlat(w)); // flat at rest, not the last curve
		CHECK(w[0] == 0.0f);
		CHECK(w[63] == 0.0f);
	}
	CHECK(pw::postLaneOf(dev.mem)->engine().resolvedFieldForTest(0, gain) == doctest::Approx(0.25f));
}

TEST_CASE("Pinwheel's lane routes from its outputs survive save and load: the rebuilt lane declares the sources again, per sample, and the route delivers") {
	using feathers::backplane::Destination;
	using feathers::backplane::Source;
	std::vector<uint8_t> body;
	size_t gain = 0;
	{
		Held dev(settings());
		const auto util = dev.add(feathers::fx::busutil::kDescriptor.traits.tag);
		gain = controlNamed(feathers::fx::busutil::kDescriptor, "Bus Gain");
		dev.lane().setField(util, gain, 0.0f);
		dev.lane().setRouteAmount(Source::core(static_cast<size_t>(pw::Out::Speed)), Destination::control(util, gain), 1.0f);
		settle(dev);
		const device::ByteSink sink { &body, [](void* ctx, const uint8_t* d, size_t n) {
			                             auto* out = static_cast<std::vector<uint8_t>*>(ctx);
			                             out->insert(out->end(), d, d + n);
		                             } };
		REQUIRE(dev.container.saveState(dev.mem, sink));
	}
	Held fresh(settings());
	REQUIRE(fresh.container.loadState(fresh.mem, body.data(), body.size()));
	REQUIRE(pw::postLaneOf(fresh.mem) != nullptr);
	const feathers::rack::RackEngine& inner = pw::postLaneOf(fresh.mem)->engine();
	CHECK(inner.macroBipolar(static_cast<size_t>(pw::Out::Spin))); // declared on the rebuilt lane
	CHECK(inner.macroWindowed(static_cast<size_t>(pw::Out::Speed))); // and read per sample there
	std::vector<float> l = phrase(48000), r = l;
	fresh.render(l, r, 512);
	REQUIRE(inner.chainLength(0) == 1);
	const float speed = coreReading(fresh, static_cast<size_t>(pw::Out::Speed));
	CHECK(speed > 0.05f); // the breeze has it turning
	CHECK(inner.resolvedFieldForTest(0, gain) == doctest::Approx(speed).epsilon(1e-6));
}

TEST_CASE("Pinwheel on a host that ticks and cuts on its tick: the lane reads each output's window as exactly the curve the outer graph renders") {
	using feathers::backplane::Destination;
	using feathers::backplane::Source;
	namespace bu = feathers::fx::busutil;
	Held dev(settings());
	const auto util = dev.add(bu::kTraits.tag);
	const size_t gain = static_cast<size_t>(bu::Param::Gain);
	dev.lane().setRouteAmount(Source::core(static_cast<size_t>(pw::Out::Rotor1)), Destination::control(util, gain), 0.5f);
	const device::ModOps& mod = *pw::kDescriptor.mod;
	const std::vector<float> in = phrase(48000);
	int ticks = 0, moving = 0;
	bool same = true;
	for (size_t at = 0; at + 64 <= in.size(); at += 64) {
		// THE HOST's TICK, THEN THE CALL ON IT (phase 0): what the outer graph reads for this tick, read before the call.
		mod.tick(dev.mem, device::ModTickContext {});
		device::NoteContext note {};
		note.tickPhase = 0;
		dev.audio.setNoteContext(dev.mem, note);
		std::array<std::array<float, feathers::device::kTickWindow>, static_cast<size_t>(pw::Out::kCount)> outer {};
		for (size_t o = 0; o < outer.size(); ++o) {
			REQUIRE(mod.renderWindow(dev.mem, o, false, 0, 0, 0, false, outer[o].data()));
		}
		std::vector<float> l(in.begin() + static_cast<long>(at), in.begin() + static_cast<long>(at) + 64), r = l;
		dev.audio.processStereo(dev.mem, l.data(), r.data(), 64);
		if (at < 24000) {
			continue;
		}
		const feathers::rack::RackEngine& inner = pw::postLaneOf(dev.mem)->engine();
		for (size_t o = 0; o < outer.size(); ++o) {
			const float* w = inner.macroWindowForTest(o);
			for (int k = 0; k < feathers::device::kTickWindow; ++k) {
				// THE CELL's SPELLING OF THE OUTER CURVE: unipolar as itself; Spin (bipolar) as itself too, via (v+1)/2 then 2x-1.
				const float v = outer[o][static_cast<size_t>(k)];
				const float want = pw::kOutputs[o].bipolar ? 2.0f * (0.5f * (std::clamp(v, -1.0f, 1.0f) + 1.0f)) - 1.0f : std::clamp(v, 0.0f, 1.0f);
				same = same && w[k] == want;
			}
			moving += o == 0 && !feathers::device::tickWindowFlat(w) ? 1 : 0;
		}
		++ticks;
	}
	CHECK(ticks > 300);
	CHECK(moving > 50);
	CHECK(same);
}

TEST_CASE("Pinwheel's Clock on silence reaches its Post-FX lane: the rotors' motion arrives as its sources, the sound exactly 0") {
	pw::Settings s;
	s.wind = 0.0f;
	s.breeze = 0.0f;
	s.feedClock = true;
	s.gust = 0.8f;
	Held dev(s);
	(void)dev.add(feathers::fx::busutil::kDescriptor.traits.tag);
	device::TransportClock clock = device::TransportClock::fromSecondsPerBeat(0.5);
	clock.playing = true;
	float most = 0.0f;
	bool silent = true;
	for (int n = 0; n < 96000; n += 64) {
		clock.songPositionBeats = static_cast<double>(n) / (0.5 * kSampleRate);
		dev.audio.setTransportClock(dev.mem, clock);
		std::vector<float> l(64, 0.0f), r(64, 0.0f);
		dev.audio.processStereo(dev.mem, l.data(), r.data(), 64);
		for (int i = 0; i < 64; ++i) {
			silent = silent && l[static_cast<size_t>(i)] == 0.0f && r[static_cast<size_t>(i)] == 0.0f;
		}
		const float* w = pw::postLaneOf(dev.mem)->engine().macroWindowForTest(static_cast<size_t>(pw::Out::Speed));
		for (int i = 0; i < 64; ++i) {
			most = std::max(most, w[i]);
		}
	}
	CHECK(most > 0.01f); // the lane's Speed source moved, with no sound in
	CHECK(silent);
	CHECK(dev.audio.holdsTail(dev.mem)); // awake while the Clock can turn them
}
