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
		static int made = 0;
		path = (std::filesystem::temp_directory_path() / ("feathers-layer-tone-" + std::to_string(::getpid()) + "-" + std::to_string(made++) + ".wav")).string();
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
		CHECK(toneIn(l, 320.0) == doctest::Approx(0.5).epsilon(0.01));
		CHECK(toneIn(l, 800.0) < 0.001);
		if (stereo) {
			CHECK(toneIn(r, 800.0) == doctest::Approx(0.5).epsilon(0.01));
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

namespace {

using feathers::fx::sampler::LayerSettings;

std::vector<uint8_t> bodyOf(const void* storage) {
	std::vector<uint8_t> out;
	feathers::device::ByteSink sink { &out, [](void* ctx, const uint8_t* data, size_t bytes) {
		                                 auto* v = static_cast<std::vector<uint8_t>*>(ctx);
		                                 v->insert(v->end(), data, data + bytes);
	                                 } };
	REQUIRE(fs::kBodyOps.saveState(storage, sink));
	return out;
}
bool loadBody(void* storage, const std::vector<uint8_t>& b) { return fs::kBodyOps.loadState(storage, b.data(), b.size()); }

/// EVERY SETTING OFF ITS DEFAULT, each at a number of its own.
LayerSettings odd() {
	LayerSettings l;
	l.start = 0.125f;
	l.end = 0.875f;
	l.semitones = -7.0f;
	l.cents = 31.0f;
	l.gainDb = -4.5f;
	l.speed = 1.5f;
	l.fadeIn = 0.03125f;
	l.fadeOut = 0.0625f;
	l.loop = 2;
	l.loopStart = 0.2f;
	l.loopEnd = 0.7f;
	l.reverse = true;
	return l;
}

/// WHAT THE SLOT IS TOLD for layer `layer`, as an FM lane's holder asks.
feathers::fmx::SlotControls slotOf(const Osc& o, int layer) {
	fs::adoptSample(o.storage);
	return fs::slotControlsOfOscillator(fs::stateOf(o.row, o.row.size()), o.storage, layer);
}

} // namespace

TEST_CASE("sampler layers: the device's controls apply on top of a layer's own — shares of its part of the file, tunes added, gains and speeds multiplied, directions turned, fades added") {
	const ToneFile file({ 320.0, 800.0 }); // 6000 frames
	Osc o;
	REQUIRE(fs::loadSample(o.storage, file.path).ok);
	o.set(P::SampleStart, 0.5f);
	o.set(P::SampleEnd, 0.75f);
	o.set(P::PitchSemi, 3.0f);
	o.set(P::Fine, 10.0f);
	o.set(P::SampleSpeed, 0.5f);
	o.set(P::SampleReverse, 1.0f);
	o.set(P::SampleFadeIn, -7.0f); // 2^-7 s: 375 frames
	o.set(P::SampleLoop, 1.0f);
	o.set(P::SampleLoopStart, 0.4f);
	REQUIRE(fs::setSampleLayerSettings(o.storage, 0, odd()));
	feathers::fmx::SlotControls a = slotOf(o, 0);
	// THE LAYER IS FRAMES 750 TO 5250, 4500 of them: the device's half is 750 + 2250, its three quarters 750 + 3375.
	CHECK(a.sampleStart == 3000.0);
	CHECK(a.sampleEnd == 4125.0);
	CHECK(a.sampleLimit == 5250.0);
	CHECK(a.coarseSemitones == -4.0f);
	CHECK(a.fineCents == 41.0f);
	CHECK(std::fabs(a.sampleGain - 0.5956621f) < 1.0e-5f); // 10^(-4.5 / 20)
	CHECK(a.sampleSpeed == 0.75);
	CHECK_FALSE(a.sampleReverse); // turned round twice
	CHECK(std::fabs(a.sampleFadeIn - 1875.0) < 1.0e-6); // 375, and the layer's 1500
	CHECK(std::fabs(a.sampleFadeOut - 3000.0) < 1.0e-6); // the layer's alone: the device's is the voice's own 2 ms, which it replaces
	CHECK(a.sampleLoopMode == feathers::fmx::SampleLoop::PingPong);
	CHECK(std::fabs(a.sampleLoopStart - 0.2) < 1.0e-6);
	CHECK(std::fabs(a.sampleLoopEnd - 0.7) < 1.0e-6);
	// A LAYER WITH NO LOOP OF ITS OWN FOLLOWS THE DEVICE'S, points and all.
	LayerSettings follows = odd();
	follows.loop = -1;
	REQUIRE(fs::setSampleLayerSettings(o.storage, 0, follows));
	a = slotOf(o, 0);
	CHECK(a.sampleLoopMode == feathers::fmx::SampleLoop::Forward);
	CHECK(std::fabs(a.sampleLoopStart - 0.4) < 1.0e-6);
	CHECK(a.sampleLoopEnd == 1.0);
	// RAW HAS NO PITCH: the layer's tune is idle with the device's.
	o.set(P::SamplePlayStyle, 2.0f);
	a = slotOf(o, 0);
	CHECK(a.coarseSemitones == 0.0f);
	CHECK(a.fineCents == 0.0f);
	// A LAYER FADES ON ITS OWN where the device has none.
	o.set(P::SampleFadeIn, static_cast<float>(fs::kParamDescs[static_cast<size_t>(P::SampleFadeIn)].min));
	CHECK(std::fabs(slotOf(o, 0).sampleFadeIn - 1500.0) < 1.0e-6);
	o.set(P::SampleFadeOut, static_cast<float>(fs::kParamDescs[static_cast<size_t>(P::SampleFadeOut)].min));
	CHECK(std::fabs(slotOf(o, 0).sampleFadeOut - 3000.0) < 1.0e-6);
}

TEST_CASE("sampler layers, by ear: a trimmed layer plays its part of the file and never past it, whatever Start and End do; its gain is heard in both ears") {
	const ToneFile file({ 320.0, 800.0 });
	const auto render = [&](const LayerSettings& l, float start, float end) {
		Osc o;
		REQUIRE(fs::loadSample(o.storage, file.path).ok);
		REQUIRE(fs::setSampleLayerSettings(o.storage, 0, l));
		o.set(P::SamplePlayStyle, 2.0f);
		o.set(P::SampleStart, start);
		o.set(P::SampleEnd, end);
		o.note(64.0f, true);
		std::vector<float> out;
		o.run(110, out);
		return out;
	};
	LayerSettings trim;
	trim.start = 0.25f;
	trim.end = 0.75f;
	// THE LAYER'S TRIM IS WHAT START AND END WOULD CUT FROM THE FILE, to the bit.
	CHECK(render(trim, 0.0f, 1.0f) == render({}, 0.25f, 0.75f));
	CHECK(render(trim, 0.0f, 1.0f) != render({}, 0.0f, 1.0f));
	// AN END BEFORE THE START plays to the LAYER'S end (frame 4500), not the file's: from frame 3900 that is 600 frames, and the file's would be 2100.
	const auto lastHeard = [](const std::vector<float>& x) {
		size_t last = 0;
		for (size_t i = 0; i < x.size(); ++i) {
			last = std::fabs(x[i]) > 0.01f ? i : last;
		}
		return last;
	};
	const size_t at = lastHeard(ear(render(trim, 0.8f, 0.5f), 0));
	CHECK(at > 560);
	CHECK(at < 720);
	LayerSettings quiet;
	quiet.gainDb = -12.0f;
	const std::vector<float> q = render(quiet, 0.0f, 1.0f);
	CHECK(std::fabs(toneIn(ear(q, 0), 320.0) - 0.5 * 0.2511886) < 0.0025);
	CHECK(std::fabs(toneIn(ear(q, 1), 800.0) - 0.5 * 0.2511886) < 0.0025);
}

TEST_CASE("sampler layers: the set — a load at the count adds a layer, a load into one keeps its settings, and layers move and go by their place") {
	const ToneFile one({ 320.0 });
	const ToneFile two({ 320.0, 800.0 });
	Osc o; // the fixture's file is layer 0
	const std::string first = fs::sampleName(o.storage);
	REQUIRE(fs::loadSample(o.storage, one.path, 1).ok);
	REQUIRE(fs::loadSample(o.storage, two.path, 2).ok);
	REQUIRE(fs::sampleLayerCount(o.storage) == 3);
	const std::string a = fs::sampleName(o.storage, 1);
	const std::string b = fs::sampleName(o.storage, 2);
	REQUIRE(a != b);
	CHECK(slotOf(o, 1).sample.channels == 1);
	CHECK(slotOf(o, 2).sample.channels == 2);
	CHECK_FALSE(slotOf(o, 3).sample.usable());
	// AN EDIT IS NO NEW FILE to a voice (it rebases a moved loop, and would not for a swapped file); a load is, and so is the same file loaded again.
	const uint64_t held = slotOf(o, 1).sampleSerial;
	const uint64_t set = fs::adoptedSetSerial(o.storage);
	REQUIRE(fs::setSampleLayerSettings(o.storage, 1, odd()));
	CHECK(slotOf(o, 1).sampleSerial == held);
	CHECK(fs::adoptedSetSerial(o.storage) != set);
	CHECK(fs::sampleLayerSettings(o.storage, 0) == LayerSettings {});
	REQUIRE(fs::loadSample(o.storage, two.path, 1).ok);
	CHECK(fs::sampleLayerCount(o.storage) == 3);
	CHECK(fs::sampleLayerSettings(o.storage, 1) == odd());
	REQUIRE(fs::loadSample(o.storage, one.path, 1).ok);
	REQUIRE(fs::moveSampleLayer(o.storage, 0, 2));
	CHECK(fs::sampleName(o.storage, 0) == a);
	CHECK(fs::sampleName(o.storage, 1) == b);
	CHECK(fs::sampleName(o.storage, 2) == first);
	CHECK(fs::sampleLayerSettings(o.storage, 0) == odd());
	REQUIRE(fs::moveSampleLayer(o.storage, 2, 0));
	CHECK(fs::sampleName(o.storage, 0) == first);
	REQUIRE(fs::removeSampleLayer(o.storage, 1));
	CHECK(fs::sampleLayerCount(o.storage) == 2);
	CHECK(fs::sampleName(o.storage, 1) == b);
	// WHAT IS NOT THERE changes nothing; a file that cannot be read adds no layer.
	CHECK_FALSE(fs::removeSampleLayer(o.storage, 2));
	CHECK_FALSE(fs::moveSampleLayer(o.storage, 0, 2));
	CHECK_FALSE(fs::setSampleLayerSettings(o.storage, -1, odd()));
	CHECK_FALSE(fs::loadSample(o.storage, one.path + ".gone.wav", 2).ok);
	CHECK(fs::sampleLayerCount(o.storage) == 2);
}

TEST_CASE("sampler layers, the patch: one neutral layer saves the bytes it always did; layers and their settings come back; a layer whose file is gone keeps its place, its pointer and its settings") {
	Osc o;
	const std::vector<uint8_t> plain = bodyOf(o.storage);
	// THE OLD BODY, restated from its format: the magic, no table, the pointer.
	std::vector<uint8_t> want { 'F', 'O', 'S', '1', 0, 0, 0, 0 };
	const std::vector<uint8_t> pointer = feathers::test::fixtureSampleBody();
	for (int i = 0; i < 4; ++i) {
		want.push_back(static_cast<uint8_t>(pointer.size() >> (8 * i)));
	}
	want.insert(want.end(), pointer.begin(), pointer.end());
	CHECK(plain == want);
	std::vector<uint8_t> saved;
	{
		const ToneFile gone({ 320.0 });
		REQUIRE(fs::loadSample(o.storage, gone.path, 1).ok);
		REQUIRE(fs::setSampleLayerSettings(o.storage, 1, odd()));
		REQUIRE(fs::loadSample(o.storage, feathers::test::fixtureSamplePath(), 2).ok);
		saved = bodyOf(o.storage);
		Osc back;
		REQUIRE(loadBody(back.storage, saved));
		REQUIRE(fs::sampleLayerCount(back.storage) == 3);
		for (int i = 0; i < 3; ++i) {
			CHECK(fs::hasSample(back.storage, i));
			CHECK(fs::sampleName(back.storage, i) == fs::sampleName(o.storage, i));
			CHECK(fs::sampleLayerSettings(back.storage, i) == fs::sampleLayerSettings(o.storage, i));
		}
		CHECK(bodyOf(back.storage) == saved);
	}
	Osc back; // the second layer's file is gone now
	REQUIRE(loadBody(back.storage, saved));
	REQUIRE(fs::sampleLayerCount(back.storage) == 3);
	CHECK(fs::hasSample(back.storage, 0));
	CHECK_FALSE(fs::hasSample(back.storage, 1));
	CHECK(fs::hasSample(back.storage, 2));
	CHECK_FALSE(fs::sampleUnavailableReason(back.storage, 1).empty());
	CHECK_FALSE(fs::sampleLoadFailure(back.storage).empty());
	CHECK_FALSE(slotOf(back, 1).sample.usable());
	CHECK(slotOf(back, 2).sample.usable());
	CHECK(bodyOf(back.storage) == saved);
	// BACK TO ONE NEUTRAL LAYER, back to the old body.
	REQUIRE(fs::removeSampleLayer(back.storage, 1));
	REQUIRE(fs::removeSampleLayer(back.storage, 1));
	CHECK(bodyOf(back.storage) == plain);
}

TEST_CASE("sampler layers, the patch: a body cut short anywhere, or padded, or claiming too many layers, is refused and changes nothing; a number out of range is held to it") {
	Osc from;
	REQUIRE(fs::setSampleLayerSettings(from.storage, 0, odd()));
	REQUIRE(fs::loadSample(from.storage, feathers::test::fixtureSamplePath(), 1).ok);
	const std::vector<uint8_t> good = bodyOf(from.storage);
	Osc o;
	const std::vector<uint8_t> before = bodyOf(o.storage);
	int refused = 0;
	for (size_t n = 1; n < good.size(); ++n) {
		refused += loadBody(o.storage, std::vector<uint8_t>(good.begin(), good.begin() + static_cast<std::ptrdiff_t>(n))) ? 0 : 1;
	}
	CHECK(refused == static_cast<int>(good.size()) - 1);
	std::vector<uint8_t> bad = good;
	bad.push_back(0);
	CHECK_FALSE(loadBody(o.storage, bad));
	bad = good;
	bad[8] = bad[9] = bad[10] = bad[11] = 0xFF; // the count
	CHECK_FALSE(loadBody(o.storage, bad));
	bad = good;
	bad[12] = 52; // a first layer with one number more than this build knows, whole and well formed
	bad.insert(bad.begin() + 16 + 48, { 0, 0, 0x80, 0x3F });
	CHECK_FALSE(loadBody(o.storage, bad));
	CHECK(bodyOf(o.storage) == before);
	// ONE NUMBER FEWER is an older record: the last setting reads its default.
	bad = good;
	bad[12] = 44;
	bad.erase(bad.begin() + 16 + 44, bad.begin() + 16 + 48);
	REQUIRE(loadBody(o.storage, bad));
	LayerSettings older = odd();
	older.reverse = false;
	CHECK(fs::sampleLayerSettings(o.storage, 0) == older);
	bad = good;
	const float wild[2] = { std::nanf(""), 1.0e9f }; // the first layer's Start and End
	std::memcpy(bad.data() + 16, wild, sizeof wild);
	REQUIRE(loadBody(o.storage, bad));
	CHECK(fs::sampleLayerSettings(o.storage, 0).start == 0.0f);
	CHECK(fs::sampleLayerSettings(o.storage, 0).end == 1.0f);
}

TEST_CASE("sampler layers: an edit of a layer under a held note is heard from the next block and restarts nothing") {
	const ToneFile file({ 320.0 });
	const auto render = [&](bool edit) {
		Osc o;
		REQUIRE(fs::loadSample(o.storage, file.path).ok);
		o.set(P::SamplePlayStyle, 2.0f);
		o.note(64.0f, true);
		std::vector<float> out;
		o.run(8, out);
		if (edit) {
			LayerSettings l;
			l.gainDb = -20.0f;
			REQUIRE(fs::setSampleLayerSettings(o.storage, 0, l));
		}
		o.run(62, out);
		return ear(out, 0);
	};
	const std::vector<float> plain = render(false);
	const std::vector<float> edited = render(true);
	CHECK(std::equal(plain.begin(), plain.begin() + 512, edited.begin()));
	float worst = 0.0f;
	for (size_t i = 1060; i < 4400; ++i) { // past the voice's own ramp: as long as the controls had stood still, 512 samples here
		worst = std::max(worst, std::fabs(edited[i] - 0.1f * plain[i])); // the same frames of the file, a tenth as loud: the read went on
	}
	CHECK(worst < 1.0e-4f);
}

namespace {

/// THREE LAYERS, a tone each: 320, 800 and 1280 Hz (each a whole number of cycles in the 3000 frames `toneIn` measures).
struct Three {
	ToneFile a { { 320.0 } };
	ToneFile b { { 800.0, 800.0 } };
	ToneFile c { { 1280.0 } };
	void into(Osc& o) const {
		REQUIRE(fs::loadSample(o.storage, a.path, 0).ok);
		REQUIRE(fs::loadSample(o.storage, b.path, 1).ok);
		REQUIRE(fs::loadSample(o.storage, c.path, 2).ok);
		o.set(P::SamplePlayStyle, 2.0f);
	}
};
/// WHICH LAYER `out` is (-1: none of them, or more than one), by the left ear's tones.
int layerHeard(const std::vector<float>& out) {
	const std::vector<float> l = ear(out, 0);
	int which = -1;
	const double hz[3] = { 320.0, 800.0, 1280.0 };
	for (int i = 0; i < 3; ++i) {
		const double level = toneIn(l, hz[i]);
		if (level > 0.45) {
			which = which == -1 ? i : -2;
		}
		else if (level > 0.005) {
			return -1;
		}
	}
	return std::max(which, -1);
}

} // namespace

TEST_CASE("sampler Layer: its travel is shared out evenly, and the note plays the layer it stands on alone") {
	const Three files;
	for (const auto& [share, want] : std::vector<std::pair<float, int>> { { 0.0f, 0 }, { 0.33f, 0 }, { 0.34f, 1 }, { 0.66f, 1 }, { 0.67f, 2 }, { 1.0f, 2 } }) {
		CAPTURE(share);
		Osc o;
		files.into(o);
		o.set(P::SampleLayer, share);
		o.note(64.0f, true);
		std::vector<float> out;
		o.run(70, out);
		CHECK(layerHeard(out) == want);
	}
	CHECK(fs::layerAtShare(0.9f, 0) == 0);
	CHECK(fs::layerAtShare(0.9f, 1) == 0);
}

TEST_CASE("sampler Layer: a note takes its layer as it starts and keeps it — while Layer moves, and while the layers are moved about — and the next note takes the new one") {
	const Three files;
	Osc o;
	files.into(o);
	o.set(P::SampleLayer, 0.5f);
	o.note(64.0f, true);
	std::vector<float> out;
	o.run(8, out);
	o.set(P::SampleLayer, 1.0f);
	o.run(8, out);
	REQUIRE(fs::moveSampleLayer(o.storage, 1, 0)); // the sounding layer to the front
	o.run(8, out);
	REQUIRE(fs::removeSampleLayer(o.storage, 1)); // and another one gone
	o.run(46, out);
	CHECK(layerHeard(out) == 1);
	o.note(64.0f, false);
	o.run(1, out);
	o.note(64.0f, true);
	out.clear();
	o.run(70, out);
	CHECK(layerHeard(out) == 2);
}

TEST_CASE("sampler Layer: a modulation that reaches the row after the note began, before it has rendered, picks the layer, and nothing of the other is heard; a key let go by then stays let go") {
	const Three files;
	const auto render = [&](bool late, bool letGo) {
		Osc o;
		files.into(o);
		o.set(P::SampleLoop, 1.0f);
		o.set(P::SamplePlay, 1.0f);
		std::vector<float> warm;
		o.run(1, warm); // the set is adopted, as it is in a running engine
		if (!late) {
			o.set(P::SampleLayer, 1.0f);
		}
		o.note(64.0f, false);
		o.note(64.0f, true);
		if (letGo) {
			o.note(64.0f, false);
		}
		if (late) {
			o.set(P::SampleLayer, 1.0f);
		}
		std::vector<float> out;
		o.run(130, out);
		return out;
	};
	CHECK(render(true, false) == render(false, false));
	CHECK(render(true, true) == render(false, true));
	CHECK(render(false, true) != render(false, false));
}

TEST_CASE("sampler Layer: a held note's layer removed gives way to the one Layer stands on; an undo of an edit, which loads the whole body again, leaves the note on its own") {
	const Three files;
	const auto render = [&](const std::function<void(Osc&)>& then) {
		Osc o;
		files.into(o);
		o.set(P::SampleLayer, 0.5f);
		o.note(64.0f, true);
		std::vector<float> out;
		o.run(8, out);
		o.set(P::SampleLayer, 0.0f);
		then(o);
		o.run(62, out);
		return out;
	};
	// Measured well past the change, so what was heard before it counts for nothing: frames 1000 on, the change at 512.
	CHECK(layerHeard(render([](Osc& o) { REQUIRE(loadBody(o.storage, bodyOf(o.storage))); })) == 1);
	CHECK(layerHeard(render([](Osc& o) { REQUIRE(fs::removeSampleLayer(o.storage, 1)); })) == 0);
}

namespace {

/// FOUR LAYERS IN CROSSFADE, a tone each (the three above and 2080 Hz), on a raw oscillator. `tuned` gives the third a speed, a tune and a gain of its own.
struct Four {
	Three three;
	ToneFile d { { 2080.0 } };
	void into(Osc& o, float mode = 1.0f) const {
		three.into(o);
		REQUIRE(fs::loadSample(o.storage, d.path, 3).ok);
		o.set(P::SampleLayerMode, mode);
	}
};
constexpr double kFourHz[4] = { 320.0, 800.0, 1280.0, 2080.0 };
/// A NOTE of `blocks` of 64 with `at(block)` called before each: the left ear.
std::vector<float> noteWith(const std::function<void(Osc&)>& before, int blocks, const std::function<void(Osc&, int)>& at) {
	Osc o;
	before(o);
	std::vector<float> out;
	o.run(1, out);
	o.note(64.0f, false);
	o.note(64.0f, true);
	out.clear();
	for (int b = 0; b < blocks; ++b) {
		at(o, b);
		o.run(1, out);
	}
	return ear(out, 0);
}
/// THE LARGEST DIFFERENCE from `from` on.
double worstFrom(const std::vector<float>& a, const std::vector<float>& b, size_t from) {
	REQUIRE(a.size() == b.size());
	double w = 0.0;
	for (size_t i = from; i < a.size(); ++i) {
		w = std::max(w, std::fabs(static_cast<double>(a[i]) - static_cast<double>(b[i])));
	}
	return w;
}
double loudestFrom(const std::vector<float>& a, size_t from) { return worstFrom(a, std::vector<float>(a.size(), 0.0f), from); }

} // namespace

TEST_CASE("sampler Crossfade: Layer stands between two layers at equal power, and on a layer plays it alone, the bits a switched note makes") {
	const Four files;
	const auto still = [](Osc&, int) {};
	const auto at = [&](float mode, float share) {
		return noteWith([&](Osc& o) { files.into(o, mode); o.set(P::SampleLayer, share); }, 70, still);
	};
	std::array<double, 4> full {};
	for (int k = 0; k < 4; ++k) {
		CAPTURE(k);
		const std::vector<float> alone = at(0.0f, (static_cast<float>(k) + 0.5f) / 4.0f);
		full[static_cast<size_t>(k)] = toneIn(alone, kFourHz[k]);
		REQUIRE(full[static_cast<size_t>(k)] > 0.45);
		CHECK(at(1.0f, static_cast<float>(k) / 3.0f) == alone);
	}
	// (position in layers, the levels of the four)
	const double half = std::sqrt(0.5);
	const std::vector<std::pair<double, std::array<double, 4>>> want { { 0.5, { half, half, 0.0, 0.0 } }, { 1.0 / 3.0, { std::sqrt(0.75), 0.5, 0.0, 0.0 } }, { 1.5, { 0.0, half, half, 0.0 } },
		                                                               { 2.0 + 2.0 / 3.0, { 0.0, 0.0, 0.5, std::sqrt(0.75) } } };
	for (const auto& [position, levels] : want) {
		CAPTURE(position);
		const std::vector<float> out = at(1.0f, static_cast<float>(position / 3.0));
		for (size_t k = 0; k < 4; ++k) {
			CAPTURE(k);
			CHECK(std::fabs(toneIn(out, kFourHz[k]) / full[k] - levels[k]) < 0.002);
		}
	}
}

TEST_CASE("sampler Crossfade: wherever Layer comes from under a held note, what is heard is what a note that stood there from the start plays: every layer keeps the note's time, with its own speed, tune and gain") {
	const Four files;
	for (const float style : { 2.0f, 0.0f }) {
		CAPTURE(style);
		const auto set = [&](Osc& o) {
			files.into(o);
			o.set(P::SamplePlayStyle, style);
			o.set(P::SampleLoop, 1.0f);
			feathers::fx::sampler::LayerSettings l;
			l.speed = 0.75f;
			l.semitones = 7.0f;
			l.gainDb = -6.0f;
			l.start = 0.1f;
			REQUIRE(fs::setSampleLayerSettings(o.storage, 2, l));
		};
		// From between the first two; beside it, onto one of them, and to a pair neither reader holds.
		for (const float to : { 1.0f / 3.0f, 0.5f, 2.5f / 3.0f, 2.0f / 3.0f, 1.0f }) {
			CAPTURE(to);
			const std::vector<float> there = noteWith([&](Osc& o) { set(o); o.set(P::SampleLayer, to); }, 110, [](Osc&, int) {});
			const std::vector<float> moved = noteWith([&](Osc& o) { set(o); o.set(P::SampleLayer, 0.5f / 3.0f); }, 110, [&](Osc& o, int b) {
				if (b == 30) {
					o.set(P::SampleLayer, to);
				}
			});
			REQUIRE(loudestFrom(there, 64 * 70) > 0.1);
			REQUIRE(worstFrom(there, moved, 0) > 0.1); // it did stand elsewhere
			CHECK(worstFrom(there, moved, 64 * 70) < 2.0e-3);
		}
	}
}

TEST_CASE("sampler Crossfade: Layer swept, and thrown, through the layers never steps the sound") {
	const Four files;
	const auto steepest = [](const std::vector<float>& x) {
		double w = 0.0;
		for (size_t i = 1; i < x.size(); ++i) {
			w = std::max(w, std::fabs(static_cast<double>(x[i]) - static_cast<double>(x[i - 1])));
		}
		return w;
	};
	const auto set = [&](Osc& o) { files.into(o); o.set(P::SampleLoop, 1.0f); };
	// The steepest a pair can be by itself: the two highest tones at half of full amplitude, equal power; and a little for the ramp.
	const double tones = 0.5 * 2.0 * 3.14159265358979323846 / 48000.0 * std::hypot(1280.0, 2080.0);
	CHECK(steepest(noteWith(set, 300, [](Osc& o, int b) { o.set(P::SampleLayer, static_cast<float>(b) / 299.0f); })) < tones + 0.03);
	// Thrown every four blocks, and every block: between the ends of the travel, both readers busy.
	for (const int every : { 1, 4 }) {
		CAPTURE(every);
		const std::vector<float> thrown = noteWith(set, 300, [&](Osc& o, int b) {
			constexpr float kStops[5] = { 0.5f / 3.0f, 2.5f / 3.0f, 1.4f / 3.0f, 1.0f, 0.0f };
			o.set(P::SampleLayer, kStops[static_cast<size_t>(b / every) % 5]);
		});
		CHECK(steepest(thrown) < tones + 0.05);
	}
}

TEST_CASE("sampler Crossfade: a handover between pairs is the same however the blocks are cut") {
	const Four files;
	const auto render = [&](int block) {
		Osc o;
		files.into(o);
		o.set(P::SampleLayer, 0.5f / 3.0f);
		std::vector<float> warm;
		o.run(1, warm);
		o.note(64.0f, false);
		o.note(64.0f, true);
		std::vector<float> out;
		for (const float to : { 0.5f / 3.0f, 2.5f / 3.0f, 0.4f / 3.0f }) {
			o.set(P::SampleLayer, to);
			for (int done = 0; done < 1536;) {
				const int n = std::min(block, 1536 - done);
				std::vector<float> l(static_cast<size_t>(n), 0.0f);
				std::vector<float> r(static_cast<size_t>(n), 0.0f);
				fs::kAudioOps.processStereo(o.storage, l.data(), r.data(), n);
				out.insert(out.end(), l.begin(), l.end());
				done += n;
			}
		}
		return out;
	};
	const std::vector<float> whole = render(256);
	CHECK(render(64) == whole);
	CHECK(render(17) == whole);
	CHECK(render(1) == whole);
}

TEST_CASE("sampler Crossfade: a layer that has ended leaves the other sounding, in its time; a One-shot holds the voice until both have") {
	const Four files;
	const auto set = [&](Osc& o) {
		files.into(o);
		feathers::fx::sampler::LayerSettings brief;
		brief.end = 0.1f; // 600 frames of 6000
		REQUIRE(fs::setSampleLayerSettings(o.storage, 2, brief));
		o.set(P::SamplePlay, 1.0f);
	};
	// The third ends at 600; Layer goes to the last at 1920, which has been running all along, and ends at 6000.
	const std::vector<float> there = noteWith([&](Osc& o) { set(o); o.set(P::SampleLayer, 1.0f); }, 110, [](Osc&, int) {});
	const std::vector<float> moved = noteWith([&](Osc& o) { set(o); o.set(P::SampleLayer, 2.0f / 3.0f); }, 110, [](Osc& o, int b) {
		if (b == 20) {
			CHECK(fs::kAudioOps.voicePlaying(o.storage, 0));
		}
		if (b == 30) {
			o.set(P::SampleLayer, 1.0f);
		}
		if (b == 108) {
			CHECK_FALSE(fs::kAudioOps.voicePlaying(o.storage, 0));
		}
	});
	CHECK(loudestFrom(std::vector<float>(moved.begin() + 64 * 16, moved.begin() + 64 * 30), 0) == 0.0);
	REQUIRE(loudestFrom(there, 64 * 60) > 0.4);
	CHECK(worstFrom(there, moved, 64 * 50) < 1.0e-4);
	CHECK(loudestFrom(moved, 64 * 104) == 0.0);
}

TEST_CASE("sampler Crossfade: a layer taken out of a held note's pair, and the set it was in freed, leaves the note on the layers there are") {
	const Four files;
	const auto set = [&](Osc& o) { files.into(o); o.set(P::SampleLoop, 1.0f); };
	// Between the second and the third; the second goes, so half way along three is the third, alone.
	const std::vector<float> out = noteWith([&](Osc& o) { set(o); o.set(P::SampleLayer, 0.5f); }, 110, [](Osc& o, int b) {
		if (b == 30) {
			REQUIRE(fs::removeSampleLayer(o.storage, 1));
		}
		if (b == 31) {
			fs::kAudioOps.service(o.storage);
		}
	});
	const std::vector<float> there = noteWith([&](Osc& o) { set(o); o.set(P::SampleLayer, 2.0f / 3.0f); }, 110, [](Osc&, int) {});
	CHECK(worstFrom(there, out, 64 * 70) < 1.0e-4);
	REQUIRE(loudestFrom(there, 64 * 70) > 0.4);
}

TEST_CASE("sampler Crossfade: a note keeps the mode it started in; the next takes the new one") {
	const Four files;
	const auto note = [&](float first, float then) {
		return noteWith([&](Osc& o) { files.into(o, first); o.set(P::SampleLayer, 0.5f / 3.0f); }, 70, [&](Osc& o, int b) {
			if (b == 8) {
				o.set(P::SampleLayerMode, then);
			}
			if (b == 12) {
				o.set(P::SampleLayer, 1.0f / 3.0f);
			}
		});
	};
	CHECK(note(0.0f, 1.0f) == note(0.0f, 0.0f));
	CHECK(note(1.0f, 0.0f) == note(1.0f, 1.0f));
	CHECK(note(0.0f, 0.0f) != note(1.0f, 1.0f));
}

TEST_CASE("sampler Crossfade: a voice rendered in stages, as a lane with devices between its oscillators is, makes the same handover to the bit") {
	const Four files;
	Osc o;
	files.into(o);
	const auto controls = [&](float share) {
		o.set(P::SampleLayer, share);
		feathers::fmx::Controls c = LaneVoice::controls(o);
		fs::LayerLatch latch;
		const fs::Settings s = fs::stateOf(o.row, o.row.size());
		(void)fs::latchLayer(o.storage, latch, s.sampleLayer, true, true);
		c.slot[0] = fs::slotControlsOfNote(s, o.storage, latch);
		return c;
	};
	const auto render = [&](bool staged) {
		auto v = std::make_unique<feathers::fmx::Voice>();
		v->setSampleRate(48000.0);
		v->reset();
		v->setControls(controls(0.5f / 3.0f));
		v->noteOn(440.0, 1);
		std::vector<float> out;
		for (const auto& [to, length] : { std::pair { 0.4f / 3.0f, 500 }, std::pair { 2.5f / 3.0f, 1500 }, std::pair { 0.6f / 3.0f, 1500 } }) {
			v->setControls(controls(to)); // the second: a ramp as long as the 500 samples since the last change: its end is no edge of a window or a block
			for (int done = 0; done < length;) {
				const int n = std::min(staged ? std::min(feathers::fmx::kMaxHost, v->hostRoomInWindow()) : feathers::fmx::kMaxHost, length - done);
				std::vector<float> l(static_cast<size_t>(n), 0.0f);
				if (staged) {
					REQUIRE(v->beginCall(l.data(), nullptr, n, false, false));
					v->renderSlots(feathers::fmx::kSlots - 1, 0);
					v->endCall();
				}
				else {
					v->renderMono(l.data(), n);
				}
				out.insert(out.end(), l.begin(), l.end());
				done += n;
			}
		}
		return out;
	};
	const std::vector<float> whole = render(false);
	CHECK(loudestFrom(whole, 200) > 0.2);
	const std::vector<float> staged = render(true);
	REQUIRE(staged.size() == whole.size());
	const auto differs = std::mismatch(whole.begin(), whole.end(), staged.begin()).first - whole.begin();
	CHECK(differs == static_cast<std::ptrdiff_t>(whole.size())); // the first sample that is not the same bits: none
	CHECK(worstFrom(whole, staged, 0) == 0.0);
}

TEST_CASE("sampler Crossfade: on a layer with a tune, speed, gain and trim of its own, a note sounds as a switched one on that layer does, in every play style") {
	const Four files;
	for (const float style : { 0.0f, 1.0f, 2.0f }) {
		CAPTURE(style);
		const auto at = [&](float mode, float share, bool own) {
			return noteWith([&](Osc& o) {
				files.into(o, mode);
				o.set(P::SamplePlayStyle, style);
				o.set(P::SampleLoop, 1.0f);
				o.set(P::SampleSpeed, 1.25f);
				if (own) {
					feathers::fx::sampler::LayerSettings l;
					l.semitones = 7.0f;
					l.cents = -20.0f;
					l.speed = -0.75f;
					l.gainDb = -6.0f;
					l.start = 0.1f;
					REQUIRE(fs::setSampleLayerSettings(o.storage, 2, l));
				}
				o.set(P::SampleLayer, share);
			}, 90, [](Osc&, int) {});
		};
		const std::vector<float> switched = at(0.0f, 0.6f, true);
		REQUIRE(loudestFrom(switched, 0) > 0.2);
		REQUIRE(worstFrom(switched, at(0.0f, 0.6f, false), 0) > 0.2);
		CHECK(worstFrom(switched, at(1.0f, 2.0f / 3.0f, true), 0) < 1.0e-3);
	}
}
