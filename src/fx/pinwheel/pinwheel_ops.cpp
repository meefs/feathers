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


#include "fx/pinwheel/pinwheel.h"
#include "fx/pinwheel/pinwheel_lanes.h"
#include "fx/pinwheel/pinwheel_types.h"

#include "backplane/axes.h"
#include "rack/inner_chain.h"
#include "rack/lazy_lane.h"

#include <algorithm>
#include <array>
#include <new>
#include <vector>

// PINWHEEL AS A HOST SEES IT: the engine (`Pinwheel`, feathers-fx) and its POST-FX LANE, a lazy `rack::InnerChain` on the
// output (SKLITTER's Post FX, held the way COMP holds its lane: `rack::LazyLane`). Built here because this target can see
// the rack. The lane runs on the device's whole output, after its mix; with nothing in it, it is no lane (no work). Its
// latency is the device's, its tail keeps the device awake, and its devices are saved in the device's body.

namespace feathers::fx::pinwheel {

namespace {

/// THE LANE'S AXES: SKLITTER's road (backlog HF). Its core sources are Pinwheel's six outputs, Rotor 1, 2, 3, Crown, Spin
/// and Speed, in `Out`'s order, so a device in the lane can be modulated by the pinwheel it sits in, per sample (each
/// published as a tick window, `RackEngine::setMacroWindowed`); no core destinations; sixteen slots.
constexpr size_t kCoreSources = static_cast<size_t>(Out::kCount);
constexpr backplane::Axes kLaneAxes {
	.coreSources = kCoreSources,
	.coreDestinations = 0,
	.deviceSlots = 16,
	.outputStride = device::kMaxDeviceOutputs,
};

struct OpsPinwheel {
	Pinwheel engine {};
	Settings state {};
	rack::LazyLane lane { kLaneAxes, "post" };
	std::vector<float> monoRight; ///< the mono road's other ear while the lane runs (sized at prepare)

	OpsPinwheel() { lane.setOnBuilt(&declareSources); }
	/// EACH CORE SOURCE's POLARITY, from the one table every outer reader is sized by (`kOutputs[n].bipolar`: Spin -1..1,
	/// the rest 0..1), so a source means the same inside the lane as outside it — AND READ PER SAMPLE (`setCoreWindowed`).
	static void declareSources(rack::InnerChain& chain) {
		for (size_t n = 0; n < kCoreSources; ++n) {
			chain.setCoreBipolar(n, kOutputs[n].bipolar);
			chain.setCoreWindowed(n, true);
		}
	}
	/// THE SIX, PUBLISHED INWARD AS TICK WINDOWS from `phase` to the tick's end (`Pinwheel::sourceWindow`; flat at rest
	/// while Off): the lane reads each per sample, its cell the tick's end.
	void publishInward(rack::InnerChain& post, int phase) {
		std::array<float, device::kTickWindow> w {};
		for (size_t n = 0; n < kCoreSources; ++n) {
			engine.sourceWindow(n, phase, w.data());
			post.publishCoreSourceWindow(n, w.data());
		}
	}
	/// WHERE THE LANE STANDS IN ITS 64-SAMPLE TICK: the holder's own tick phase when the host says (`NoteContext::tickPhase`,
	/// a host that cuts on the tick), else carried along the stream. The lane is put on it each block (`alignTickPhase`).
	int lanePhase_ = 0;
	int hostPhase_ = -1;
	OpsPinwheel(const OpsPinwheel&) = delete;
	OpsPinwheel& operator=(const OpsPinwheel&) = delete;

	void setFields(const float* fields, size_t fieldsPresent) {
		Row row {};
		const size_t take = std::min(fieldsPresent, row.size());
		for (size_t i = 0; i < take; ++i) {
			row[i] = fields[i];
		}
		state = stateOf(row, take).settings;
		engine.setTarget(state);
	}

	/// THE LANE FOR THIS BLOCK — COMP's `beginBlock`: picked up once a host block, or null; a lane holding nothing is none.
	rack::InnerChain* beginBlock() {
		rack::InnerChain* const running = lane.take();
		if (running == nullptr) {
			return nullptr;
		}
		running->beginHostBlock();
		return running->engine().chainLength(0) > 0 ? running : nullptr;
	}
	void endBlock() {
		if (rack::InnerChain* const running = lane.running(); running != nullptr) {
			running->endHostBlock();
		}
	}

	/// THE LANE's PHASE FOR THIS CALL: the host's, where it says.
	void takePhase() {
		if (hostPhase_ >= 0) {
			lanePhase_ = hostPhase_ % device::kTickWindow;
			hostPhase_ = -1;
		}
	}
	void advancePhase(int frames) { lanePhase_ = (lanePhase_ + frames) % device::kTickWindow; }
	/// **WITH A LANE, CUT ONLY WHERE A LANE TICK BEGINS.** Each piece publishes the six as tick windows from its phase, then
	/// runs the engine and the lane over it. The lane resolves a windowed control over its whole tick at each piece and its
	/// devices read from their phase, so a piece that starts mid-tick re-publishes the same look-ahead from there. A host
	/// that cuts on the tick hands calls inside one tick: no cut at all. Without one, a block is cut at most once a tick:
	/// the windows must be read from the look-ahead before the engine consumes it. The engine running in pieces is the
	/// sound to the bit, as the mono road shows.
	void processStereo(float* left, float* right, int frames) {
		rack::InnerChain* const post = beginBlock();
		takePhase();
		if (post == nullptr) {
			engine.processStereo(left, right, frames);
			advancePhase(frames);
		}
		else {
			post->alignTickPhase(lanePhase_);
			for (int at = 0; at < frames;) {
				const int n = std::min(frames - at, device::kTickWindow - lanePhase_);
				publishInward(*post, lanePhase_);
				engine.processStereo(left + at, right + at, n);
				post->process(left + at, right + at, n);
				advancePhase(n);
				at += n;
			}
		}
		endBlock();
	}
	void processMono(float* mono, int frames) {
		rack::InnerChain* const post = beginBlock();
		takePhase();
		if (post == nullptr || monoRight.empty()) {
			engine.processMono(mono, frames);
			advancePhase(frames);
		}
		else {
			// THE LANE IS STEREO: the mono road runs as a pair (its left is the stereo road's left), and the lane on that.
			post->alignTickPhase(lanePhase_);
			for (int at = 0; at < frames;) {
				const int n = std::min({ frames - at, static_cast<int>(monoRight.size()), device::kTickWindow - lanePhase_ });
				publishInward(*post, lanePhase_);
				std::copy(mono + at, mono + at + n, monoRight.begin());
				engine.processStereo(mono + at, monoRight.data(), n);
				post->process(mono + at, monoRight.data(), n);
				advancePhase(n);
				at += n;
			}
		}
		endBlock();
	}
	[[nodiscard]] bool holdsTail() const noexcept { return engine.holdsTail() || lane.holdsTail(); }
	[[nodiscard]] uint32_t laneLatency(double sampleRate) const noexcept {
		const rack::InnerChain* owned = lane.owned();
		return owned != nullptr ? owned->latencySamples(sampleRate) : 0;
	}
};

OpsPinwheel* asWheel(void* storage) noexcept {
	return static_cast<OpsPinwheel*>(storage);
}
const OpsPinwheel* asWheel(const void* storage) noexcept {
	return static_cast<const OpsPinwheel*>(storage);
}

rack::LazyLane& laneOf(void* storage) {
	return asWheel(storage)->lane;
}

using LaneOps = rack::LazyLaneOps<&laneOf, kPostLaneId>;

} // namespace

rack::InnerChain* postLaneOf(void* surface) noexcept {
	return surface != nullptr ? asWheel(surface)->lane.owned() : nullptr;
}
const rack::InnerChain* postLaneOf(const void* surface) noexcept {
	return postLaneOf(const_cast<void*>(surface));
}
rack::InnerChain* ensurePostLane(void* surface) {
	return surface != nullptr ? asWheel(surface)->lane.ensure() : nullptr;
}
const Pinwheel& engineOf(const void* storage) {
	return asWheel(storage)->engine;
}

const device::ContainerOps kContainerOps = LaneOps::make();

const device::AudioOps kAudioOps {
	.stateBytes = sizeof(OpsPinwheel),
	.stateAlign = alignof(OpsPinwheel),
	.construct = [](void* storage) { new (storage) OpsPinwheel {}; },
	.destruct = [](void* storage) { asWheel(storage)->~OpsPinwheel(); },
	.prepare = [](void* storage, double sampleRate, int maxFrames) {
		OpsPinwheel& o = *asWheel(storage);
		o.engine.prepare(sampleRate);
		// THE LANE, AND THE MONO ROAD's OTHER EAR — the one place either allocates.
		o.lane.prepare(sampleRate, std::max(maxFrames, 256));
		o.monoRight.assign(static_cast<size_t>(std::max(maxFrames, 256)), 0.0f);
	},
	.reset = [](void* storage) {
		OpsPinwheel& o = *asWheel(storage);
		o.engine.reset();
		if (o.lane.owned() != nullptr) {
			o.lane.owned()->reset();
		}
	},
	.setFields = [](void* storage, const float* fields, size_t fieldsPresent) {
		asWheel(storage)->setFields(fields, fieldsPresent);
	},
	// THE NOTE AND THE CLOCK REACH THE LANE TOO — a keytracking filter or a synced delay inside it needs them.
	.setNoteContext = [](void* storage, const device::NoteContext& note) {
		asWheel(storage)->engine.setTickPhase(note.tickPhase);
		asWheel(storage)->hostPhase_ = note.tickPhase;
		asWheel(storage)->lane.setNoteContext(note);
	},
	.setTransportClock = [](void* storage, const device::TransportClock& clock) {
		asWheel(storage)->engine.setTransportClock(clock);
		asWheel(storage)->lane.setTransportClock(clock);
	},
	.processStereo = [](void* storage, float* left, float* right, int frames) {
		asWheel(storage)->processStereo(left, right, frames);
	},
	.processMono = [](void* storage, float* mono, int frames) { asWheel(storage)->processMono(mono, frames); },
	.setReadingsSink = [](void* storage, device::ReadingsSink sink) { asWheel(storage)->engine.setReadingsSink(sink); },
	// THE AUDIO HALF OF THE OUTER GATE, cached for a lane not built yet.
	.setOuterSources = [](void* storage, const device::OuterSources& outer) { asWheel(storage)->lane.setOuterSources(outer); },
	// THE LANE's DEVICES' LATENCY IS THE DEVICE's (the engine has none).
	.latencySamples = [](const void* storage, const float*, size_t, double sampleRate) -> uint32_t {
		return storage != nullptr ? asWheel(storage)->laneLatency(std::max(sampleRate, 1.0)) : 0u;
	},
	.holdsTail = [](const void* storage) { return asWheel(storage)->holdsTail(); },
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
	// EACH ROTOR's WINDOW AS AN EAR PAIR while its Spread is not 0 (`SourceDesc::pairWhile`): the right ear its petals on.
	.outputPairAt = [](const void* storage, size_t output) { return asWheel(storage)->engine.outputPair(output); },
	// THE TICK AS A CURVE: the very samples the sound is shaped by (`Pinwheel::tick`).
	.renderWindow = [](const void* storage, size_t output, bool forNote, int32_t, int16_t, int16_t, bool rightEar, float* window) {
		return !forNote && asWheel(storage)->engine.renderWindow(output, window, rightEar);
	},
};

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
		return listensToNotes(t);
	},
};

} // namespace feathers::fx::pinwheel
