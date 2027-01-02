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

#include "dsp/basic_shapes.h"
#include "fx/fmsource/fm_source_slot.h"
#include "fx/fmsource/fm_source_types.h"
#include "fx/wavetable/wavetable_user.h"
#include "fx/sampler/sample_holder.h"
#include "fx/sampler/sample_reader.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <new>
#include <vector>

// FM SOURCE'S RENDER PATH — one slot of the FM voice, added to the buffer.
//
// **THE VOICE'S OWN KERNELS, ONE SLOT OF THEM.** The device holds an `fmx::Voice` with its slot A set from the row and the other three Off, so what it adds is what the
// engine's slot adds (the oversampled render and its decimation included), to the bit. See `GroupedVoice` for why the result never depends on how the host cut its blocks.
//
// **INSIDE AN FM RACK THE HOLDER RENDERS, AND THE DEVICE IS ITS SLOT'S ROW** (`setSlaved`): the four slots are one voice there, so the routes between them can reach each other, and the device
// adds nothing of its own.

namespace feathers::fx::fmsource {

namespace {

/// The state starts with the imported table's holder (`wavetable::UserHolder`), so the body and import roads of the Wavetable kind find it at the instance's start.
struct OpsFmSource : wavetable::UserHolder {
	/// THE SAMPLE KIND'S FILE (`sampler::SampleHolder`): posted on the message thread, adopted at the FM Rack's drain, read by the voice through `adoptedSample`. After the table's holder, which must stay first.
	sampler::SampleHolder sample;
	Settings state {};
	GroupedVoice voice;
	double sampleRate = 48000.0;
	double noteHz = 261.6255653005986;
	float notePitch = 60.0f;
	size_t voiceSlot = 0;
	/// A NOTE IS OWED (a reset, or the first sound): it starts when its pitch arrives (`setNoteContext`), or at the first sample if none comes.
	bool startPending = true;
	/// THE HOLDER RENDERS THIS SLOT (an FM Rack's lane): the device is its row and adds nothing.
	bool slaved = false;
	/// THE KEY AS THE LAST NOTE CONTEXT SAID IT: its fall is the release a One-shot sample follows (`GroupedVoice::release`).
	bool gateHeld = false;
	/// THE SERIAL OF THE SAMPLE THE VOICE WAS LAST HANDED (alone, outside an FM lane).
	uint64_t adoptedSerial = 0;
	/// PULLED FROM A BUS INSTANCE (`pullHandBlocks`): a voice instance of the slot (a lane runs one per note). It holds no sample of its own: it reads its bus instance's, as the Sampler's voices do.
	bool isVoice = false;
	/// A VOICE'S SAMPLE: the bus instance's running one, taken at the block's start (`pullHandBlocks`). LIFETIME: owned by the bus instance's holder, which parks a replaced sample for the message
	/// thread to free (`service`); a voice reads it only inside a block, after the pull of that block, and is pulled again before it renders again.
	const sampler::SampleData* borrowed = nullptr;
	/// THE ENGINE RUNS THIS BUS INSTANCE (`pullHandBlocks` named itself the source): a bench instance, which no engine pulls, plays as it always did.
	bool engineHosted = false;
	/// A KEY WENT DOWN since the bus instance last began a read, and a SAMPLE READ THE KEY BEGAN IS RUNNING (`sampleBus`).
	bool keyOwed = false;
	bool keyStarted = false;
	/// THE BUS INSTANCE OF A SAMPLE KIND IN AN ENGINE: it sounds the file only from a key. Anything else it is made to run for (switched on, the kind changed, a file loaded, the voices all gone and the bus the rest
	/// of the lane) starts nothing: a Basic oscillator is a drone there, and a file is not. A voice instance is a note's own and always began with it.
	[[nodiscard]] bool sampleBus() const noexcept { return engineHosted && !isVoice && state.kind == static_cast<int>(Kind::Sample); }
	/// THE BUS INSTANCE'S READ ENDS where nothing but a key may begin one: a reset, the device off, a kind change.
	void dropKey() noexcept {
		keyOwed = false;
		keyStarted = false;
	}
	/// THE BUS INSTANCE ADOPTED THIS BLOCK, for its voices (`beginSharedBlock`): its own `process` must not adopt again in the block they read the sample in.
	bool sharedThisBlock = false;

	[[nodiscard]] fmx::Controls controlsOf() const {
		fmx::Controls c;
		for (fmx::SlotControls& s : c.slot) {
			s = offSlot();
		}
		// ALONE (outside an FM lane) THE OSCILLATOR PLAYS ITS OWN SAMPLE, adopted at its block's start (`process`); an imported table is still silent here, as the Wavetable device's is (no
		// table is adopted outside a holder, so the adopted table is none).
		c.slot[0] = slotControlsOfNote(state, this, layer);
		c.master = 1.0f;
		c.width = 0.0f;
		c.snap = false;
		return c;
	}

	/// THE VOICE'S TWO EARS ARE RENDERED APART: a two-channel file (its second channel is the right ear's), or a stack that Spread pans. Nothing else here
	/// differs between the ears, so anything else is one signal to both, as cheap as it was. Once on it stays on until the next note begins: a Spread turned
	/// to nothing ramps there, and a file swapped for a mono one leaves no step.
	bool stereo = false;
	/// THE LAYER THE NOTE PLAYS, still to be settled until its first block renders: the note's own modulation may reach the row after the note began.
	LayerLatch layer;
	bool layerPending = true;
	/// THE KEY LET GO since the note began (a note begun again before it rendered is let go again).
	bool released = false;
	void letGo() {
		released = true;
		voice.release();
	}
	/// THE CONTROLS CHANGED. A note that has rendered nothing and now picks another layer begins again on it, so nothing of the first is ramped from.
	void controlsChanged() {
		if (!voice.started()) {
			return;
		}
		if (layerPending) {
			LayerLatch now;
			(void)latchLayer(this, now, state.sampleLayer, state.sampleLayerMode == 1, true);
			if (now.crossfade != layer.crossfade || (now.crossfade ? now.share != layer.share : now.id != layer.id)) {
				const bool up = released;
				begin();
				if (up) {
					letGo();
				}
				return;
			}
		}
		voice.setControls(controlsForVoice());
	}
	/// THE CONTROLS FOR THE VOICE (`controlsOf`), noting whether they need the two ears.
	[[nodiscard]] fmx::Controls controlsForVoice() {
		(void)latchLayer(this, layer, state.sampleLayer, state.sampleLayerMode == 1, layerPending);
		const fmx::Controls c = controlsOf();
		const fmx::SlotControls& own = c.slot[0];
		const auto twoEars = [](const fmx::SampleView& v) { return v.usable() && v.channels == 2; };
		stereo = stereo || (own.kind == fmx::Kind::Sample && (twoEars(own.sample) || (own.layered && twoEars(own.other.sample)))) || (own.parts > 1 && own.spread > 0.0f);
		return c;
	}

	void begin() {
		stereo = false;
		layerPending = true;
		released = false;
		voice.begin(controlsForVoice(), sampleRate, noteHz, noiseSeedFor(voiceSlot, notePitch));
		startPending = false;
	}

	void process(float* left, float* right, int frames) {
		if (slaved) {
			return;
		}
		if (!state.enabled) {
			dropKey(); // switched off: a key held or struck meanwhile is not owed when it comes back
			return;
		}
		// THE BLOCK'S START IS THIS INSTANCE'S DRAIN: a sample posted on the message thread is taken here (the one it replaces parked for the message thread to free: `service`), and the voice is
		// handed its view when the serial moved. Audio thread; nothing allocated.
		if (!isVoice) {
			if (!sharedThisBlock) {
				sample.slot.adopt();
			}
			sharedThisBlock = false;
		}
		const uint64_t serial = adoptedSetSerial(this);
		if (serial != adoptedSerial) {
			adoptedSerial = serial;
			controlsChanged();
		}
		if (sampleBus()) {
			if (keyOwed) {
				begin();
				keyOwed = false;
				keyStarted = true;
			}
			else if (!keyStarted || !voice.started()) {
				return; // no key began a read: nothing sounds
			}
		}
		else if (startPending || !voice.started()) {
			begin();
		}
		layerPending = false;
		voice.renderAdd(left, right, frames, stereo && right != nullptr);
	}
};

OpsFmSource& asOps(void* storage) { return *static_cast<OpsFmSource*>(storage); }
const OpsFmSource& asOps(const void* storage) { return *static_cast<const OpsFmSource*>(storage); }

/// THE VOICE'S READ OF A SAMPLE: the Sampler's own band-limited point read.
float readSampleAt(const void* data, int channel, double frame, double step) noexcept {
	return sampler::readPoint(*static_cast<const sampler::SampleBuffers*>(data), channel, frame, step);
}

/// THE BODY'S HEADER when a sample is held: a magic, then the table's bytes and the sample's pointer, each led by its length. Without a sample the body is the table's alone, as it always was.
constexpr uint8_t kBodyMagic[4] = { 'F', 'O', 'S', '1' };
constexpr uint8_t kLayersMagic[4] = { 'F', 'O', 'S', '2' };
void putLe32(std::vector<uint8_t>& out, uint32_t v) {
	for (int i = 0; i < 4; ++i) {
		out.push_back(static_cast<uint8_t>(v >> (8 * i)));
	}
}
uint32_t le32At(const uint8_t* p) {
	return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 | static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
}

/// A LAYER'S SETTINGS AS THE BODY STORES THEM: eleven numbers then the direction, in this order, 4 bytes each. A later build may add more at the end; a shorter record reads the rest at their defaults.
constexpr size_t kLayerFields = 12;
std::array<float, kLayerFields> fieldsOf(const sampler::LayerSettings& l) {
	return { l.start, l.end, l.semitones, l.cents, l.gainDb, l.speed, l.fadeIn, l.fadeOut, static_cast<float>(l.loop), l.loopStart, l.loopEnd, l.reverse ? 1.0f : 0.0f };
}
/// THE SETTINGS FROM THOSE NUMBERS, each held to its range (a number that is none reads as the default).
sampler::LayerSettings settingsFrom(const std::array<float, kLayerFields>& f) {
	const std::array<float, kLayerFields> def = fieldsOf({});
	const auto at = [&](size_t i, float lo, float hi) { return std::isfinite(f[i]) ? std::clamp(f[i], lo, hi) : def[i]; };
	sampler::LayerSettings l;
	l.start = at(0, 0.0f, 1.0f);
	l.end = at(1, 0.0f, 1.0f);
	l.semitones = std::round(at(2, -48.0f, 48.0f));
	l.cents = at(3, -100.0f, 100.0f);
	l.gainDb = at(4, -60.0f, 24.0f);
	l.speed = at(5, -4.0f, 4.0f);
	l.fadeIn = at(6, 0.0f, sampler::LayerSettings::kMaxFade);
	l.fadeOut = at(7, 0.0f, sampler::LayerSettings::kMaxFade);
	l.loop = static_cast<int>(std::lround(at(8, -1.0f, 2.0f)));
	l.loopStart = at(9, 0.0f, 1.0f);
	l.loopEnd = at(10, 0.0f, 1.0f);
	l.reverse = at(11, 0.0f, 1.0f) >= 0.5f;
	return l;
}

/// THE LAYER `at` as the device holds it, or null.
const sampler::HeldLayer* heldLayer(const void* storage, int at) {
	const std::vector<sampler::HeldLayer>& layers = asOps(storage).sample.layers;
	return at >= 0 && static_cast<size_t>(at) < layers.size() ? &layers[static_cast<size_t>(at)] : nullptr;
}
const sampler::SampleBuffers* heldBuffers(const void* storage, int at) {
	const sampler::HeldLayer* l = heldLayer(storage, at);
	return l != nullptr && l->buffers != nullptr && l->buffers->frames > 0 ? l->buffers.get() : nullptr;
}

} // namespace

SampleLoad loadSample(void* storage, const std::string& path, int layer) {
	const sampler::LoadResult r = sampler::holderLoadFile(asOps(storage).sample, static_cast<size_t>(std::max(layer, 0)), path);
	return SampleLoad { r.ok, r.reason };
}

void clearSample(void* storage) { sampler::holderClear(asOps(storage).sample); }

int sampleLayerCount(const void* storage) { return static_cast<int>(asOps(storage).sample.layers.size()); }

sampler::LayerSettings sampleLayerSettings(const void* storage, int layer) {
	const sampler::HeldLayer* l = heldLayer(storage, layer);
	return l != nullptr ? l->settings : sampler::LayerSettings {};
}

bool setSampleLayerSettings(void* storage, int layer, const sampler::LayerSettings& settings) {
	if (heldLayer(storage, layer) == nullptr) {
		return false;
	}
	sampler::SampleHolder& h = asOps(storage).sample;
	h.layers[static_cast<size_t>(layer)].settings = settingsFrom(fieldsOf(settings));
	sampler::holderPublish(h);
	return true;
}

bool removeSampleLayer(void* storage, int layer) {
	if (heldLayer(storage, layer) == nullptr) {
		return false;
	}
	sampler::SampleHolder& h = asOps(storage).sample;
	h.layers.erase(h.layers.begin() + layer);
	sampler::holderPublish(h);
	return true;
}

bool moveSampleLayer(void* storage, int from, int to) {
	if (heldLayer(storage, from) == nullptr || heldLayer(storage, to) == nullptr) {
		return false;
	}
	sampler::SampleHolder& h = asOps(storage).sample;
	const auto at = h.layers.begin();
	if (from < to) {
		std::rotate(at + from, at + from + 1, at + to + 1);
	}
	else {
		std::rotate(at + to, at + from, at + from + 1);
	}
	sampler::holderPublish(h);
	return true;
}

std::string sampleName(const void* storage, int layer) {
	const sampler::HeldLayer* l = heldLayer(storage, layer);
	return l != nullptr ? sampler::displayName(l->pointer.path) : std::string {};
}

bool hasSample(const void* storage, int layer) { return heldBuffers(storage, layer) != nullptr; }

std::string sampleUnavailableReason(const void* storage, int layer) {
	const sampler::HeldLayer* l = heldLayer(storage, layer);
	if (l == nullptr) {
		return "No sample loaded.";
	}
	return l->status == sampler::LoadError::Ok ? std::string {} : std::string(sampler::reasonText(l->status));
}

std::string sampleLoadFailure(const void* storage) { return asOps(storage).sample.failure; }

void noteSampleLoadFailure(void* storage, const std::string& line) { asOps(storage).sample.failure = line; }

std::string sampleSessionNote(const void* storage, int layer) {
	const sampler::HeldLayer* l = heldLayer(storage, layer);
	return l != nullptr && l->sessionOnly ? std::string(sampler::kSessionOnlyNote) : std::string();
}

std::vector<float> samplePeaks(const void* storage, int layer) {
	const sampler::SampleBuffers* b = heldBuffers(storage, layer);
	return b != nullptr ? b->peaks : std::vector<float> {};
}

double sampleSeconds(const void* storage, int layer) {
	const sampler::SampleBuffers* b = heldBuffers(storage, layer);
	return b != nullptr && b->rate > 0.0 ? static_cast<double>(b->frames) / b->rate : 0.0;
}

uint64_t sampleSerial(const void* storage, int layer) { return heldBuffers(storage, layer) != nullptr ? heldLayer(storage, layer)->serial : 0; }

std::vector<float> samplePeaksSpan(const void* storage, double lo, double hi, int columns, int layer) {
	std::vector<float> out(static_cast<size_t>(std::max(columns, 0)), 0.0f);
	const sampler::SampleBuffers* d = heldBuffers(storage, layer);
	if (d == nullptr || d->levels.empty() || columns <= 0 || !(hi > lo)) {
		return out;
	}
	const sampler::SampleLevel& level = d->levels.front();
	const double frames = static_cast<double>(d->frames);
	for (int c = 0; c < columns; ++c) {
		const double a = (lo + (hi - lo) * static_cast<double>(c) / static_cast<double>(columns)) * frames;
		const double b = (lo + (hi - lo) * static_cast<double>(c + 1) / static_cast<double>(columns)) * frames;
		const size_t from = static_cast<size_t>(std::clamp(std::floor(a), 0.0, frames));
		const size_t to = std::max(from + 1, static_cast<size_t>(std::clamp(std::ceil(b), 0.0, frames)));
		float peak = 0.0f;
		for (size_t i = from; i < to && i < d->frames; ++i) {
			for (const std::vector<float>& ch : level.ch) {
				if (!ch.empty()) {
					peak = std::max(peak, std::fabs(ch[sampler::kPad + i]));
				}
			}
		}
		out[static_cast<size_t>(c)] = peak;
	}
	return out;
}

void adoptSample(void* storage) noexcept { asOps(storage).sample.slot.adopt(); }

namespace {
/// THE SET THE VOICE READS: this instance's, or its bus instance's.
const sampler::SampleData* setInUse(const void* storage) noexcept {
	const OpsFmSource& ops = asOps(storage);
	return ops.isVoice ? ops.borrowed : ops.sample.slot.running();
}
} // namespace

int adoptedLayerCount(const void* storage) noexcept {
	const sampler::SampleData* d = setInUse(storage);
	return d != nullptr ? static_cast<int>(d->layers.size()) : 0;
}
uint64_t adoptedLayerId(const void* storage, int layer) noexcept { return layer >= 0 && layer < adoptedLayerCount(storage) ? setInUse(storage)->layers[static_cast<size_t>(layer)].id : 0; }

int latchLayer(const void* storage, LayerLatch& latch, float share, bool crossfade, bool fresh) noexcept {
	const sampler::SampleData* d = setInUse(storage);
	const int count = d != nullptr ? static_cast<int>(d->layers.size()) : 0;
	if (count == 0) {
		latch = {};
		return 0;
	}
	const auto idAt = [&](int i) { return d->layers[static_cast<size_t>(i)].id; };
	if (!fresh) {
		if (latch.at < count && idAt(latch.at) == latch.id) {
			return latch.at;
		}
		for (int i = 0; i < count; ++i) {
			if (idAt(i) == latch.id) {
				latch.at = i;
				return i;
			}
		}
	}
	if (fresh) {
		latch.crossfade = crossfade && count > 1;
		latch.share = share;
	}
	latch.at = layerAtShare(share, count);
	latch.id = idAt(latch.at);
	return latch.at;
}

uint64_t adoptedSetSerial(const void* storage) noexcept {
	const sampler::SampleData* d = setInUse(storage);
	return d != nullptr ? d->serial : 0;
}

fmx::SampleView adoptedLayer(const void* storage, int layer, uint64_t* serial, const sampler::LayerSettings** settings) noexcept {
	const sampler::SampleData* d = setInUse(storage);
	const sampler::SampleLayer* l = d != nullptr && layer >= 0 && static_cast<size_t>(layer) < d->layers.size() ? &d->layers[static_cast<size_t>(layer)] : nullptr;
	if (settings != nullptr) {
		*settings = l != nullptr ? &l->settings : nullptr;
	}
	const bool plays = l != nullptr && !l->empty();
	if (serial != nullptr) {
		*serial = plays ? l->serial : 0;
	}
	fmx::SampleView v;
	if (!plays) {
		return v;
	}
	v.data = l->buffers.get();
	v.read = &readSampleAt;
	v.frames = static_cast<double>(l->buffers->frames);
	v.peak = l->buffers->peak;
	v.rate = l->buffers->rate;
	v.channels = static_cast<int>(l->buffers->channels);
	return v;
}

fmx::SampleView adoptedSample(const void* storage, uint64_t* serial) noexcept { return adoptedLayer(storage, 0, serial, nullptr); }

const device::BodyOps kBodyOps {
    .saveState =
        [](const void* storage, const device::ByteSink& sink) {
	        std::vector<uint8_t> table;
	        device::ByteSink toTable { &table, [](void* ctx, const uint8_t* data, size_t bytes) {
		                                  auto* out = static_cast<std::vector<uint8_t>*>(ctx);
		                                  out->insert(out->end(), data, data + bytes);
	                                  } };
	        if (!wavetable::kBodyOps.saveState(storage, toTable)) {
		        return false;
	        }
	        const std::vector<sampler::HeldLayer>& layers = asOps(storage).sample.layers;
	        if (layers.empty()) {
		        sink(table.data(), table.size()); // no sample: the table's body alone, byte for byte as before
		        return true;
	        }
	        const bool plain = layers.size() == 1 && layers.front().settings == sampler::LayerSettings {};
	        const uint8_t* const magic = plain ? kBodyMagic : kLayersMagic;
	        std::vector<uint8_t> out(magic, magic + 4);
	        putLe32(out, static_cast<uint32_t>(table.size()));
	        out.insert(out.end(), table.begin(), table.end());
	        if (!plain) {
		        putLe32(out, static_cast<uint32_t>(layers.size()));
		        for (const sampler::HeldLayer& l : layers) {
			        putLe32(out, static_cast<uint32_t>(4 * kLayerFields));
			        for (const float f : fieldsOf(l.settings)) {
				        uint32_t bits = 0;
				        std::memcpy(&bits, &f, sizeof bits);
				        putLe32(out, bits);
			        }
			        const std::vector<uint8_t> p = sampler::encodePointer(true, l.pointer);
			        putLe32(out, static_cast<uint32_t>(p.size()));
			        out.insert(out.end(), p.begin(), p.end());
		        }
		        sink(out.data(), out.size());
		        return true;
	        }
	        const std::vector<uint8_t> pointer = sampler::encodePointer(true, layers.front().pointer);
	        putLe32(out, static_cast<uint32_t>(pointer.size()));
	        out.insert(out.end(), pointer.begin(), pointer.end());
	        sink(out.data(), out.size());
	        return true;
        },
    // A BODY WITHOUT THE HEADER IS A TABLE'S (every patch saved before the Sample kind): the sample is cleared. One with it is split, each half to its own reader.
    .loadState =
        [](void* storage, const uint8_t* data, size_t bytes) {
	        OpsFmSource& ops = asOps(storage);
	        const auto is = [&](const uint8_t* magic) { return bytes >= 4 && data != nullptr && std::memcmp(data, magic, 4) == 0; };
	        const bool layered = is(kLayersMagic);
	        if (!layered && !is(kBodyMagic)) {
		        if (!wavetable::kBodyOps.loadState(storage, data, bytes)) {
			        return false; // nobody's body: the sample stays with the table
		        }
		        sampler::holderClear(ops.sample);
		        return true;
	        }
	        if (bytes < 8) {
		        return false;
	        }
	        const size_t tableBytes = le32At(data + 4);
	        if (tableBytes > bytes - 8 || bytes - 8 - tableBytes < 4) {
		        return false;
	        }
	        // EVERYTHING IS READ BEFORE ANYTHING IS TAKEN: a body refused part way leaves the instance as it was.
	        std::vector<sampler::HeldLayer> layers;
	        if (layered) {
		        const uint8_t* at = data + 8 + tableBytes;
		        size_t left = bytes - 8 - tableBytes;
		        const auto word = [&](uint32_t& v) {
			        if (left < 4) {
				        return false;
			        }
			        v = le32At(at);
			        at += 4;
			        left -= 4;
			        return true;
		        };
		        uint32_t count = 0;
		        if (!word(count) || count < 1 || count > sampler::kMaxLayers) {
			        return false;
		        }
		        for (uint32_t i = 0; i < count; ++i) {
			        sampler::HeldLayer l;
			        std::array<float, kLayerFields> f = fieldsOf({});
			        uint32_t fieldBytes = 0;
			        if (!word(fieldBytes) || fieldBytes % 4 != 0 || fieldBytes > 4 * kLayerFields || fieldBytes > left) {
				        return false; // more settings than this build knows: refused, so that they are kept rather than dropped
			        }
			        for (size_t k = 0; k < fieldBytes / 4; ++k) {
				        uint32_t bits = 0;
				        (void)word(bits);
				        std::memcpy(&f[k], &bits, sizeof bits);
			        }
			        l.settings = settingsFrom(f);
			        uint32_t pointerBytes = 0;
			        bool has = false;
			        if (!word(pointerBytes) || pointerBytes > left || !sampler::decodePointer(at, pointerBytes, has, l.pointer) || !has) {
				        return false;
			        }
			        at += pointerBytes;
			        left -= pointerBytes;
			        layers.push_back(std::move(l));
		        }
		        if (left != 0 || !wavetable::kBodyOps.loadState(storage, data + 8, tableBytes)) {
			        return false;
		        }
		        sampler::holderFollow(ops.sample, std::move(layers));
		        return true;
	        }
	        const uint8_t* pointerAt = data + 8 + tableBytes + 4;
	        const size_t pointerBytes = le32At(data + 8 + tableBytes);
	        if (pointerBytes != bytes - 12 - tableBytes) {
		        return false;
	        }
	        bool has = false;
	        sampler::HeldLayer one;
	        if (pointerBytes > 0 && !sampler::decodePointer(pointerAt, pointerBytes, has, one.pointer)) {
		        return false;
	        }
	        if (!wavetable::kBodyOps.loadState(storage, data + 8, tableBytes)) {
		        return false;
	        }
	        if (!has) {
		        sampler::holderClear(ops.sample);
		        return true;
	        }
	        layers.push_back(std::move(one));
	        sampler::holderFollow(ops.sample, std::move(layers));
	        return true;
        },
    // THE LARGEST BODY: the table's own cap, the header, and every layer's settings and pointer (the Sampler's body bound) with their two lengths.
    .maxBodyBytes = wavetable::kMaxBodyBytes + kSampleBodyHeaderBytes + sampler::kMaxLayers * (8 + 4 * kLayerFields + sampler::kMaxBodyBytes),
};

const Settings& settingsOf(const void* storage) noexcept { return asOps(storage).state; }

void setSlaved(void* storage, bool slaved) noexcept { asOps(storage).slaved = slaved; }

const device::AudioOps kAudioOps {
    .stateBytes = sizeof(OpsFmSource),
    .stateAlign = alignof(OpsFmSource),
    .construct = [](void* storage) { new (storage) OpsFmSource(); },
    .destruct = [](void* storage) { asOps(storage).~OpsFmSource(); },
    .prepare =
        [](void* storage, double sampleRate, int) {
	        OpsFmSource& ops = asOps(storage);
	        warmShapeTables(); // built once here on the message thread, never lazily on the audio thread
	        sampler::warmSincBank(); // the sample read's kernels, likewise
	        ::feathers::wavetable::ensureBuiltins(); // the built-in tables: once per process, here, so the Wavetable kind finds them built
	        ops.sampleRate = std::max(sampleRate, 1.0);
	        ops.startPending = true;
        },
    // AS IF JUST SWITCHED ON: a per-voice instance is reset at every note, so the oscillator starts with it.
    .reset =
        [](void* storage) {
	        asOps(storage).startPending = true;
	        asOps(storage).dropKey();
        },
    .setFields =
        [](void* storage, const float* fields, size_t fieldsPresent) {
	        Row row {};
	        const size_t take = std::min(fieldsPresent, row.size());
	        for (size_t i = 0; i < take; ++i) {
		        row[i] = fields[i];
	        }
	        OpsFmSource& ops = asOps(storage);
	        const int kindBefore = ops.state.kind;
	        ops.state = stateOf(row, take);
	        if (ops.state.kind != kindBefore) {
		        ops.dropKey(); // a new kind starts nothing: a read the old one had is not the new one's
	        }
	        ops.controlsChanged();
        },
    // THE NOTE'S PITCH: a new note starts here, a held one follows it (glide and bend are folded in).
    .setNoteContext =
        [](void* storage, const device::NoteContext& note) {
	        OpsFmSource& ops = asOps(storage);
	        ops.notePitch = note.pitchSemitones;
	        ops.noteHz = 440.0 * std::exp2((static_cast<double>(note.pitchSemitones) - 69.0) / 12.0);
	        if (ops.slaved) {
		        return;
	        }
	        if (ops.sampleBus()) {
		        // A KEY BEGINS THE BUS INSTANCE'S READ, at its next block (`process`); here only the pitch follows and a fall releases.
		        // A RISE IS A KEY ONLY WHERE THE BUS INSTANCE IS THE PLAYER: told `beginSharedBlock` this block, the slot runs per voice (the voice stage or the fan), the voices play the notes, and the bus instance is the rest,
		        // which a fan fades out over the piece a note arrives in: a read begun on that rise would sound at the fade's weight, a burst at full level ahead of the voice's own attack.
		        if (note.gate && !ops.gateHeld && !ops.sharedThisBlock) {
			        ops.keyOwed = true;
		        }
		        if (ops.voice.started()) {
			        ops.voice.setFrequency(ops.noteHz);
			        if (ops.gateHeld && !note.gate) {
				        ops.letGo();
			        }
		        }
	        }
	        else if (ops.startPending) {
		        ops.begin();
	        }
	        else {
		        ops.voice.setFrequency(ops.noteHz); // a legato note or a glide: the read goes on, nothing latched again
		        if (ops.gateHeld && !note.gate) {
			        ops.letGo();
		        }
		        // A KEY STRUCK AFTER THE LAST ONE LET GO is a new note for a Sample, on a voice the host kept (Legato reuses it, a One-shot holds it): the read begins again at the play point. A key struck over a
		        // HELD one never sees the gate fall, so a legato move goes on as it did. (The Sampler's `setNoteContext` does the same; so does the FM Rack's gate edge.)
		        else if (note.gate && !ops.gateHeld && ops.state.kind == static_cast<int>(Kind::Sample) && ops.voice.started()) {
			        ops.begin();
		        }
	        }
	        ops.gateHeld = note.gate;
        },
    .processStereo = [](void* storage, float* left, float* right, int frames) { asOps(storage).process(left, right, frames); },
    .processMono = [](void* storage, float* mono, int frames) { asOps(storage).process(mono, nullptr, frames); },
    .windowedControls = {},
    .setFieldWindows = nullptr,
    // IT GENERATES, SO A BUS INSTANCE HOLDS SOUND WHILE IT CAN MAKE ANY (asked of a bus instance only: a per-voice one ends with its voice).
    .holdsTail =
        [](const void* storage) {
	        const OpsFmSource& ops = asOps(storage);
	        // A SAMPLE KIND THAT HAS RUN OFF, FADED OUT OR HAS NO SAMPLE, ITS TAIL RUNG OUT, holds nothing: done is decided by the output (`fmx::Voice::sampleQuiet`).
	        if (ops.sampleBus() && !ops.keyStarted && !ops.keyOwed) {
		        return false; // no key began a read here: nothing to hold
	        }
	        return ops.state.enabled && ops.state.level > 0.0f && !(ops.state.kind == static_cast<int>(Kind::Sample) && ops.voice.sampleQuiet());
        },
    .setSidechain = nullptr,
    // A VOICE READS ITS BUS INSTANCE'S SAMPLE, at the block's start, after the bus adopted (`beginSharedBlock`): a lane runs one instance per note, and the file is posted to the slot's own.
    .pullHandBlocks =
        [](void* storage, const void* source) {
	        OpsFmSource& ops = asOps(storage);
	        if (source == storage) {
		        ops.engineHosted = true; // the engine's own bus instance (every block it runs: `runDevice`)
	        }
	        else {
		        ops.isVoice = true; // PULLED FROM A BUS INSTANCE: a lane's voice (`setVoice` alone says nothing: a bench instance is told its voice and has no bus instance to read)
		        ops.borrowed = asOps(source).sample.slot.running();
	        }
        },
    .setVoice = [](void* storage, size_t voice) { asOps(storage).voiceSlot = voice; },
    // THE BUS INSTANCE, WHILE ITS VOICES RUN: the one place a new sample is adopted, before any voice reads it this block.
    .beginSharedBlock =
        [](void* storage, const float*, size_t, int) {
	        OpsFmSource& ops = asOps(storage);
	        ops.sample.slot.adopt();
	        ops.sharedThisBlock = true;
        },
    // THE MESSAGE THREAD'S BEAT: the samples the audio thread retired are freed here (and at the next post).
    .service = [](void* storage) { asOps(storage).sample.slot.collect(); },
    // **A ONE-SHOT SAMPLE HOLDS ITS VOICE PAST THE KEY** until the read has run off its region and its tail has rung out (`fmx::Voice::sampleHolding`), never at the read's end alone.
    // LIFETIME: this keeps a released voice alive; the host asks it on the AUDIO THREAD, after the block that rendered it. Inside an FM Rack the holder renders and the device holds nothing.
    .voicePlaying =
        [](const void* storage, size_t) {
	        const OpsFmSource& ops = asOps(storage);
	        return ops.state.enabled && !ops.slaved && ops.voice.sampleHolding();
        },
};

} // namespace feathers::fx::fmsource
