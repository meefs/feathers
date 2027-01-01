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

// SAMPLER LAYERS: the Oscillator's Sample kind holding several files. First, what one file sounds like, pinned before a layer existed: a patch of one
// layer must go on making these bits.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include "doctest.h"

#include "fx/fmsource/fm_source_slot.h"
#include "fx/fmsource/fm_source_types.h"
#include "platform_pin.h"
#include "sampler_fixture.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <new>
#include <set>
#include <string>
#include <vector>

namespace {

namespace fs = feathers::fx::fmsource;
using P = fs::Param;

/// THE OSCILLATOR ALONE, through its own operations as a host runs it, holding the fixture's stereo file.
struct Osc {
	void* storage = nullptr;
	fs::Row row {};
	float pitch = 64.0f;
	Osc() {
		const feathers::device::AudioOps& ops = fs::kAudioOps;
		storage = ::operator new(ops.stateBytes, std::align_val_t(ops.stateAlign));
		ops.construct(storage);
		ops.prepare(storage, 48000.0, 256);
		fs::Settings s;
		s.kind = static_cast<int>(fs::Kind::Sample);
		s.level = 1.0f;
		row = fs::rowOf(s);
		REQUIRE(fs::loadSample(storage, feathers::test::fixtureSamplePath()).ok);
	}
	~Osc() {
		fs::kAudioOps.destruct(storage);
		::operator delete(storage, std::align_val_t(fs::kAudioOps.stateAlign));
	}
	Osc(const Osc&) = delete;
	Osc& operator=(const Osc&) = delete;
	void set(P p, float v) {
		row[static_cast<size_t>(p)] = v;
		fs::kAudioOps.setFields(storage, row.data(), row.size());
	}
	void note(float at, bool gate) {
		pitch = at;
		feathers::device::NoteContext n {};
		n.pitchSemitones = at;
		n.gate = gate;
		fs::kAudioOps.setNoteContext(storage, n);
	}
	/// `blocks` of 64, left then right of each, onto the end of `out`.
	void run(int blocks, std::vector<float>& out) {
		for (int b = 0; b < blocks; ++b) {
			float l[64] = {};
			float r[64] = {};
			fs::kAudioOps.processStereo(storage, l, r, 64);
			out.insert(out.end(), l, l + 64);
			out.insert(out.end(), r, r + 64);
		}
	}
};

/// ONE SETTING OF THE CONTROLS, and what moves while it plays (`during`, before the second half).
struct Shape {
	const char* name;
	std::function<void(Osc&)> before;
	std::function<void(Osc&)> during;
	/// Measured before layers existed (the pinned platform): the device by itself, and the stereo voice an FM lane plays.
	uint64_t device;
	uint64_t stereo;
};

/// THE SAME ROW AS AN FM LANE'S HOLDER PLAYS IT: the slot's controls in a voice of its own, the file's two channels apart.
struct LaneVoice {
	fs::GroupedVoice voice;
	static double hz(float pitch) { return 440.0 * std::exp2((static_cast<double>(pitch) - 69.0) / 12.0); }
	static feathers::fmx::Controls controls(const Osc& o) {
		fs::adoptSample(o.storage);
		feathers::fmx::Controls c;
		for (feathers::fmx::SlotControls& slot : c.slot) {
			slot = fs::offSlot();
		}
		c.slot[0] = fs::slotControlsOfOscillator(fs::stateOf(o.row, o.row.size()), o.storage);
		c.master = 1.0f;
		c.width = 0.0f;
		c.snap = false;
		return c;
	}
	void run(int blocks, std::vector<float>& out) {
		for (int b = 0; b < blocks; ++b) {
			float l[64] = {};
			float r[64] = {};
			voice.renderAdd(l, r, 64, true);
			out.insert(out.end(), l, l + 64);
			out.insert(out.end(), r, r + 64);
		}
	}
};

std::vector<float> playStereo(const Shape& shape) {
	Osc o;
	o.set(P::Level, 1.0f);
	shape.before(o);
	LaneVoice lane;
	lane.voice.begin(LaneVoice::controls(o), 48000.0, LaneVoice::hz(64.0f), 7);
	std::vector<float> out;
	lane.run(20, out);
	if (shape.during) {
		shape.during(o);
		lane.voice.setControls(LaneVoice::controls(o));
		lane.voice.setFrequency(LaneVoice::hz(o.pitch));
	}
	lane.run(20, out);
	lane.voice.release();
	lane.run(40, out);
	return out;
}

std::vector<float> play(const Shape& shape) {
	Osc o;
	o.set(P::Level, 1.0f);
	shape.before(o);
	o.note(64.0f, true);
	std::vector<float> out;
	o.run(20, out);
	if (shape.during) {
		shape.during(o);
	}
	o.run(20, out);
	o.note(64.0f, false);
	o.run(40, out);
	return out;
}

uint64_t bitsOf(const std::vector<float>& x) {
	uint64_t h = 1469598103934665603ull;
	for (const float f : x) {
		uint32_t u = 0;
		std::memcpy(&u, &f, sizeof u);
		for (int b = 0; b < 4; ++b) {
			h ^= static_cast<uint8_t>(u >> (8 * b));
			h *= 1099511628211ull;
		}
	}
	return h;
}

const std::vector<Shape>& shapes() {
	static const std::vector<Shape> all {
		{ "as loaded", [](Osc&) {}, {}, 8839042335454546019ull, 12858490258471247865ull },
		{ "one-shot, region", [](Osc& o) { o.set(P::SamplePlay, 1.0f); o.set(P::SampleStart, 0.2f); o.set(P::SampleEnd, 0.7f); }, {}, 15684962824535193659ull, 8064768972299906132ull },
		{ "forward loop with a seam", [](Osc& o) { o.set(P::SampleLoop, 1.0f); o.set(P::SampleLoopStart, 0.3f); o.set(P::SampleLoopEnd, 0.6f); o.set(P::SampleCrossfade, 0.25f); }, {}, 12909957116496609247ull, 13706083017650920813ull },
		{ "ping-pong, one-shot", [](Osc& o) { o.set(P::SampleLoop, 2.0f); o.set(P::SampleLoopStart, 0.1f); o.set(P::SampleLoopEnd, 0.5f); o.set(P::SamplePlay, 1.0f); }, {}, 848058228852934967ull, 17113737542781543554ull },
		{ "reverse loop", [](Osc& o) { o.set(P::SampleReverse, 1.0f); o.set(P::SampleLoop, 1.0f); o.set(P::SampleLoopStart, 0.4f); o.set(P::SampleCrossfade, 0.1f); }, {}, 4271669550094101987ull, 16599409975688770158ull },
		{ "fades", [](Osc& o) { o.set(P::SampleFadeIn, -7.0f); o.set(P::SampleFadeOut, -6.0f); }, {}, 7903895543997974563ull, 15556895481868755359ull },
		{ "half speed, then backwards", [](Osc& o) { o.set(P::SampleSpeed, 0.5f); }, [](Osc& o) { o.set(P::SampleSpeed, -0.75f); }, 3749823967031637191ull, 5573645674292520568ull },
		{ "offset", [](Osc& o) { o.set(P::SampleEnd, 0.5f); o.set(P::SampleOffset, 0.3f); o.set(P::SampleLoop, 1.0f); }, {}, 17659154495176281239ull, 9166388682928700365ull },
		{ "fixed, tuned", [](Osc& o) { o.set(P::SamplePlayStyle, 1.0f); o.set(P::PitchSemi, 5.0f); o.set(P::SampleRoot, 57.0f); }, {}, 5347459329038990751ull, 9900244097931889167ull },
		{ "raw", [](Osc& o) { o.set(P::SamplePlayStyle, 2.0f); o.set(P::SamplePlay, 1.0f); }, {}, 14101857567397040519ull, 7730398236184944560ull },
		{ "half key follow, low root", [](Osc& o) { o.set(P::SampleKeyFollow, 0.5f); o.set(P::SampleRoot, 48.0f); }, {}, 11359301796063127743ull, 5880957996358932597ull },
		{ "a loop moved as it plays", [](Osc& o) { o.set(P::SampleLoop, 1.0f); }, [](Osc& o) { o.set(P::SampleLoopStart, 0.5f); o.set(P::SampleEnd, 0.9f); }, 14119695949241505955ull, 384473063409583630ull },
		{ "the file swapped as it plays", [](Osc& o) { o.set(P::SampleLoop, 1.0f); }, [](Osc& o) { REQUIRE(fs::loadSample(o.storage, feathers::test::fixtureSamplePath()).ok); }, 9500463748981531835ull, 4253340398352387415ull },
		{ "a stack of five, apart", [](Osc& o) { o.set(P::StackCount, 5.0f); o.set(P::StackDetune, 30.0f); o.set(P::StackSpread, 1.0f); o.set(P::SampleLoop, 1.0f); }, {}, 4600138937986591271ull, 15275374908312735679ull },
		{ "a glide and a level move", [](Osc& o) { o.set(P::SampleLoop, 2.0f); }, [](Osc& o) { o.note(70.0f, true); o.set(P::Level, 0.4f); }, 9183761753051755463ull, 12442968649679736981ull },
	};
	return all;
}

} // namespace

TEST_CASE("sampler layers, the pin: one file, in every setting the Sample kind has, makes the bits it made before layers existed") {
	std::set<uint64_t> seen;
	for (const Shape& shape : shapes()) {
		const std::string name = shape.name;
		CAPTURE(name);
		const std::vector<float> alone = play(shape);
		const std::vector<float> lane = playStereo(shape);
		// NOT VACUOUS, on every platform: both sound, the lane's ears are the file's two channels, and no two settings are one sound.
		const auto peakOf = [](const std::vector<float>& x) {
			float p = 0.0f;
			for (const float v : x) {
				p = std::max(p, std::fabs(v));
			}
			return p;
		};
		CHECK(peakOf(alone) > 0.2f);
		CHECK(peakOf(lane) > 0.2f);
		float apart = 0.0f;
		for (size_t b = 0; b + 128 <= lane.size(); b += 128) {
			for (size_t i = 0; i < 64; ++i) {
				apart = std::max(apart, std::fabs(lane[b + i] - lane[b + 64 + i]));
			}
		}
		CHECK(apart > 0.1f);
		if (name != "the file swapped as it plays") { // the same file again: it may be a plain loop under another name
			CHECK(seen.insert(bitsOf(alone)).second);
		}
		CAPTURE(bitsOf(alone));
		CAPTURE(bitsOf(lane));
#if FEATHERS_PINNED_PLATFORM
		// THE DEVICE BY ITSELF PLAYED ITS LEFT EAR TO BOTH when this was measured; it plays the file's two channels now, and its left ear is the same.
		std::vector<float> leftTwice = alone;
		for (size_t b = 0; b + 128 <= leftTwice.size(); b += 128) {
			std::copy_n(leftTwice.begin() + static_cast<std::ptrdiff_t>(b), 64, leftTwice.begin() + static_cast<std::ptrdiff_t>(b) + 64);
		}
		if (name != "a stack of five, apart") { // its parts are panned now, so its left ear is not the fold of them all
			CHECK(bitsOf(leftTwice) == shape.device);
		}
		CHECK(bitsOf(lane) == shape.stereo);
#endif
	}
}

namespace {

/// A FILE OF TONES, one frequency a channel (48 kHz, 32-bit float, from the format's own layout), gone with the case.
struct ToneFile {
	static constexpr size_t kFrames = 6000;
	std::string path;
	std::vector<double> hz;
	explicit ToneFile(std::vector<double> tones) : hz(std::move(tones)) {
		path = (std::filesystem::temp_directory_path() / ("feathers-layer-tone-" + std::to_string(::getpid()) + "-" + std::to_string(hz.size()) + ".wav")).string();
		const auto channels = static_cast<uint32_t>(hz.size());
		const auto bytes = static_cast<uint32_t>(kFrames * 4 * channels);
		std::vector<uint8_t> b;
		const auto put = [&b](uint32_t v, int n) {
			for (int i = 0; i < n; ++i) {
				b.push_back(static_cast<uint8_t>(v >> (8 * i)));
			}
		};
		const auto tag = [&b](const char* text) { b.insert(b.end(), text, text + 4); };
		tag("RIFF");
		put(36 + bytes, 4);
		tag("WAVE");
		tag("fmt ");
		put(16, 4);
		put(3, 2);
		put(channels, 2);
		put(48000, 4);
		put(48000 * 4 * channels, 4);
		put(4 * channels, 2);
		put(32, 2);
		tag("data");
		put(bytes, 4);
		for (size_t i = 0; i < kFrames; ++i) {
			for (const double f : hz) {
				const float v = static_cast<float>(0.5 * std::sin(2.0 * 3.14159265358979323846 * f * static_cast<double>(i) / 48000.0));
				uint32_t bits = 0;
				std::memcpy(&bits, &v, 4);
				put(bits, 4);
			}
		}
		std::ofstream(path, std::ios::binary | std::ios::trunc).write(reinterpret_cast<const char*>(b.data()), static_cast<std::streamsize>(b.size()));
	}
	~ToneFile() { std::filesystem::remove(path); }
};

/// ONE EAR of a render of 64-frame blocks (left, right, left, ...).
std::vector<float> ear(const std::vector<float>& x, size_t which) {
	std::vector<float> out;
	for (size_t b = 0; b + 128 <= x.size(); b += 128) {
		out.insert(out.end(), x.begin() + static_cast<std::ptrdiff_t>(b + 64 * which), x.begin() + static_cast<std::ptrdiff_t>(b + 64 * which + 64));
	}
	return out;
}
/// HOW MUCH of a tone is in frames 1000..4000 of `x`: its amplitude, by projection on the two phases.
double toneIn(const std::vector<float>& x, double hz) {
	double c = 0.0;
	double s = 0.0;
	for (size_t i = 1000; i < 4000; ++i) {
		const double a = 2.0 * 3.14159265358979323846 * hz * static_cast<double>(i) / 48000.0;
		c += x[i] * std::cos(a);
		s += x[i] * std::sin(a);
	}
	return 2.0 * std::hypot(c, s) / 3000.0;
}

} // namespace

TEST_CASE("sampler ears: outside an FM lane a two-channel file plays its left channel in the left ear and its right in the right; a mono file is one signal in both, to the bit") {
	const ToneFile both({ 320.0, 800.0 }); // whole numbers of cycles in the measured 3000 frames, so each is absent from the other exactly
	const ToneFile one({ 320.0 });
	for (const bool stereo : { true, false }) {
		CAPTURE(stereo);
		Osc o;
		REQUIRE(fs::loadSample(o.storage, stereo ? both.path : one.path).ok);
		o.set(P::SamplePlayStyle, 2.0f);
		o.note(64.0f, true);
		std::vector<float> out;
		o.run(70, out);
		const std::vector<float> l = ear(out, 0);
		const std::vector<float> r = ear(out, 1);
		CHECK(toneIn(l, 320.0) == doctest::Approx(0.5).epsilon(0.02));
		CHECK(toneIn(l, 800.0) < 0.001);
		if (stereo) {
			CHECK(toneIn(r, 800.0) == doctest::Approx(0.5).epsilon(0.02));
			CHECK(toneIn(r, 320.0) < 0.001);
		}
		else {
			CHECK(l == r);
		}
	}
}

TEST_CASE("sampler ears: outside an FM lane a stack's Spread pans its copies, as the voice's own stereo render does, to the bit; at no Spread both ears are one signal") {
	for (const float spread : { 1.0f, 0.0f }) {
		CAPTURE(spread);
		Osc o;
		o.set(P::Kind, static_cast<float>(fs::Kind::Basic));
		o.set(P::StackCount, 4.0f);
		o.set(P::StackDetune, 25.0f);
		o.set(P::StackSpread, spread);
		o.note(57.0f, true);
		std::vector<float> out;
		o.run(40, out);
		LaneVoice want;
		want.voice.begin(LaneVoice::controls(o), 48000.0, LaneVoice::hz(57.0f), 7);
		std::vector<float> ref;
		want.run(40, ref);
		CHECK(out == ref);
		CHECK((ear(out, 0) == ear(out, 1)) == (spread == 0.0f));
	}
}

TEST_CASE("sampler ears: a Spread turned up under a held note, between blocks that are no multiple of four, plays what was rendered ahead in both ears") {
	Osc o;
	o.set(P::Kind, static_cast<float>(fs::Kind::Basic));
	o.set(P::StackCount, 4.0f);
	o.set(P::StackDetune, 25.0f);
	o.note(57.0f, true);
	float l[64] = {};
	float r[64] = {};
	fs::kAudioOps.processStereo(o.storage, l, r, 61); // three samples are kept for the next call
	o.set(P::StackSpread, 1.0f);
	float l2[61] = {};
	float r2[61] = {};
	fs::kAudioOps.processStereo(o.storage, l2, r2, 61);
	CHECK(std::fabs(l2[0]) > 0.01f);
	for (int i = 0; i < 3; ++i) {
		CHECK(r2[i] == l2[i]);
	}
	float apart = 0.0f;
	for (int i = 40; i < 61; ++i) {
		apart = std::max(apart, std::fabs(l2[i] - r2[i]));
	}
	CHECK(apart > 0.01f); // and then the ears do part
}
