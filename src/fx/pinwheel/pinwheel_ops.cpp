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
#include <new>
#include <vector>

// PINWHEEL AS A HOST SEES IT: the engine (`Pinwheel`, feathers-fx) and its POST-FX LANE, a lazy `rack::InnerChain` on the
// output (SKLITTER's Post FX, held the way COMP holds its lane: `rack::LazyLane`). Built here because this target can see
// the rack. The lane runs on the device's whole output, after its mix; with nothing in it, it is no lane (no work). Its
// latency is the device's, its tail keeps the device awake, and its devices are saved in the device's body.

namespace feathers::fx::pinwheel {

namespace {

/// THE LANE'S AXES: COMP's and the Delay's (no core sources or destinations; sixteen slots).
constexpr backplane::Axes kLaneAxes {
	.coreSources = 0,
	.coreDestinations = 0,
	.deviceSlots = 16,
	.outputStride = device::kMaxDeviceOutputs,
};

struct OpsPinwheel {
	Pinwheel engine {};
	Settings state {};
	rack::LazyLane lane { kLaneAxes, "post" };
	std::vector<float> monoRight; ///< the mono road's other ear while the lane runs (sized at prepare)

	OpsPinwheel() = default;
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

	void processStereo(float* left, float* right, int frames) {
		rack::InnerChain* const post = beginBlock();
		engine.processStereo(left, right, frames);
		if (post != nullptr) {
			post->process(left, right, frames);
		}
		endBlock();
	}
	void processMono(float* mono, int frames) {
		rack::InnerChain* const post = beginBlock();
		if (post == nullptr || monoRight.empty()) {
			engine.processMono(mono, frames);
		}
		else {
			// THE LANE IS STEREO: the mono road runs as a pair (its left is the stereo road's left), and the lane on that.
			for (int at = 0; at < frames;) {
				const int n = std::min(frames - at, static_cast<int>(monoRight.size()));
				std::copy(mono + at, mono + at + n, monoRight.begin());
				engine.processStereo(mono + at, monoRight.data(), n);
				post->process(mono + at, monoRight.data(), n);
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
	.processStereo = [](void* storage, float* left, float* right, int frames) {
		asWheel(storage)->processStereo(left, right, frames);
	},
	.processMono = [](void* storage, float* mono, int frames) { asWheel(storage)->processMono(mono, frames); },
	// THE NOTE AND THE CLOCK REACH THE LANE TOO — a keytracking filter or a synced delay inside it needs them.
	.setNoteContext = [](void* storage, const device::NoteContext& note) {
		asWheel(storage)->engine.setTickPhase(note.tickPhase);
		asWheel(storage)->lane.setNoteContext(note);
	},
	.setTransportClock = [](void* storage, const device::TransportClock& clock) {
		asWheel(storage)->engine.setTransportClock(clock);
		asWheel(storage)->lane.setTransportClock(clock);
	},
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
	// THE TICK AS A CURVE: the very samples the sound is shaped by (`Pinwheel::tick`).
	.renderWindow = [](const void* storage, size_t output, bool forNote, int32_t, int16_t, int16_t, bool, float* window) {
		return !forNote && asWheel(storage)->engine.renderWindow(output, window);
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
