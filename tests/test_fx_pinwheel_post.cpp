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

#include "fx/busutil/busutil_types.h"
#include "fx/pinwheel/pinwheel.h"
#include "fx/pinwheel/pinwheel_lanes.h"
#include "fx/pinwheel/pinwheel_types.h"
#include "plugin/device_registry.h"
#include "rack/inner_chain.h"
#include "rack/rack_bridge.h"
#include "rack/rack_state.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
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
	Held dev(settings());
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
