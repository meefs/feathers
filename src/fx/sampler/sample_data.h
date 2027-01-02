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

#pragma once

#include "fx/sampler/sample_file.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

// THE SAMPLE, AS THE AUDIO THREAD READS IT, AND HOW IT GETS THERE.
//
// **ONE `SampleData` PER LOADED FILE, IMMUTABLE ONCE POSTED.** Built on the message thread from a decoded file: each
// channel at the file's own rate, padded with zeros on both sides so a read never checks a bound, plus the octave
// levels a pitched-up read uses (each a 2:1 half-band decimation of the one before, so a read an octave or more up
// takes its samples from a level whose content already fits under the output's Nyquist). Its `serial` is stamped when
// it is built, from a process-wide counter, and is the identity a voice keys on: a pointer is not an identity under a
// reused allocation.
//
// **WHO OWNS WHAT, AND WHEN IT IS FREED** (the user wavetable's pattern, `wavetable::UserSlot`). The device's BUS
// instance holds a `SampleSlot`. The message thread posts a `SampleData` into `pending_` by an atomic exchange; the
// audio thread, at the drain (`adopt`, before any voice renders in the block), moves it into `running_` and parks the
// one it replaced in `retired_`. Voices read `running()` at the same drain (`AudioOps::pullHandBlocks`), so after the
// drain that parked a `SampleData` nobody reads it. The message thread frees what is parked at its next post or
// `collect`. The audio thread never allocates or frees.

namespace feathers::fx::sampler {

/// THE ZERO SAMPLES ON EACH SIDE OF EVERY CHANNEL: at least half the longest read kernel.
inline constexpr size_t kPad = 32;
/// THE MOST OCTAVE LEVELS BELOW THE FILE: a read up to 2^kMaxLevels times the file's rate is alias-free; beyond, the
/// top level is read and what lies over the Nyquist folds.
inline constexpr int kMaxLevels = 6;

struct SampleLevel {
	/// `frames` samples per channel at `kPad` .. `kPad + frames`, zeros outside. `ch[1]` is empty for mono.
	std::array<std::vector<float>, 2> ch;
	size_t frames = 0;
};

/// THE AUDIO ITSELF, immutable once built, and shared: two loads of one unchanged file (a rebuild of the chain, the same
/// file in two devices) share one copy (`cachedBuffers`). Freed on the message thread with its last `SampleData`.
struct SampleBuffers {
	double rate = 48000.0;
	unsigned channels = 1;
	size_t frames = 0;
	/// levels[0] is the file; levels[k] is it at rate / 2^k.
	std::vector<SampleLevel> levels;
	/// THE CARD'S PICTURE: peak magnitude per bucket over `frames` (max of the channels), `kPeakBuckets` of them.
	std::vector<float> peaks;
	/// THE FILE'S LARGEST MAGNITUDE over every frame and channel, stamped here at the build (message thread): 0 is an all-zero file, which a One-shot does not hold a voice for.
	float peak = 0.0f;
};
inline constexpr size_t kPeakBuckets = 1024;

/// A LAYER'S OWN SETTINGS, which the device's controls apply on top of (`fmsource::slotControlsOfOscillator`). At these defaults a layer is neutral: its file sounds as it does alone.
struct LayerSettings {
	float start = 0.0f; ///< the part of the file the layer is: shares of the file. The device's Start, End, Offset and loop points are shares of this part.
	float end = 1.0f;
	float semitones = 0.0f; ///< added to the device's pitch (nothing in Raw, which has none)
	float cents = 0.0f;
	float gainDb = 0.0f;
	float speed = 1.0f; ///< multiplies the device's Speed
	float fadeIn = 0.0f; ///< seconds of the file, added to the device's fade (0: none of its own)
	float fadeOut = 0.0f;
	static constexpr float kMaxFade = 2.0f; ///< the device's own longest
	int loop = -1; ///< -1: the device's loop and its points. 0..2 (off, forward, ping-pong): this layer's own, with the points below
	float loopStart = 0.0f; ///< shares of what plays, as the device's are
	float loopEnd = 1.0f;
	bool reverse = false; ///< turns the device's direction round
	friend bool operator==(const LayerSettings&, const LayerSettings&) = default;
};

/// ONE LAYER OF A SET: a file's buffers (null: the file could not be read, and the layer keeps its place), the serial of that file's load (a voice keys on it, so an edit of the settings is no
/// new file), and its settings.
struct SampleLayer {
	uint64_t serial = 0;
	/// THE LAYER ITSELF, whatever its place, its file or its settings become: what a sounding note holds on to.
	uint64_t id = 0;
	std::shared_ptr<const SampleBuffers> buffers;
	LayerSettings settings;
	[[nodiscard]] bool empty() const noexcept { return buffers == nullptr || buffers->frames == 0; }
};

/// ONE PUBLISH OF A SAMPLE: the buffers and the serial a voice keys on. An empty one (no buffers) is "no sample".
/// A DEVICE WITH LAYERS publishes them all in `layers`, as one immutable set, and leaves `buffers` null; `serial` is then the set's, new at every edit.
struct SampleData {
	uint64_t serial = 0;
	std::shared_ptr<const SampleBuffers> buffers;
	std::string name;
	std::vector<SampleLayer> layers;
	[[nodiscard]] bool empty() const noexcept {
		for (const SampleLayer& l : layers) {
			if (!l.empty()) {
				return false;
			}
		}
		return buffers == nullptr || buffers->frames == 0;
	}
};

/// BUILD THE BUFFERS FROM A DECODED FILE (message thread): the levels and the peaks. Null when `d` holds nothing.
[[nodiscard]] std::shared_ptr<const SampleBuffers> buildSampleBuffers(const Decoded& d);
/// A PUBLISH of `buffers` (null: "no sample"), with a fresh serial from a process-wide counter (message thread).
[[nodiscard]] SampleData* makeSampleData(std::shared_ptr<const SampleBuffers> buffers, const std::string& name);
/// A PUBLISH of a set of layers, likewise; and a fresh serial for a file just loaded into one.
[[nodiscard]] SampleData* makeLayerSet(std::vector<SampleLayer> layers);
[[nodiscard]] uint64_t nextSampleSerial() noexcept;
/// FREE ONE (message thread).
void freeSampleData(SampleData* data) noexcept;

/// **THE BUFFERS ALREADY BUILT FOR A FILE**, by a key the caller makes from what identifies the file's content without
/// reading it (its resolved path, size and modification time) plus the hash it was verified against. Null when none is
/// alive. Thread-safe; message thread in practice.
[[nodiscard]] std::shared_ptr<const SampleBuffers> cachedBuffers(const std::string& key);
void rememberBuffers(const std::string& key, const std::shared_ptr<const SampleBuffers>& buffers);

/// TEST ONLY: how many `SampleData` and `SampleBuffers` exist now.
[[nodiscard]] long liveSampleDataForTest() noexcept;
[[nodiscard]] long liveSampleBuffersForTest() noexcept;

class SampleSlot {
public:
	SampleSlot() = default;
	~SampleSlot();
	SampleSlot(const SampleSlot&) = delete;
	SampleSlot& operator=(const SampleSlot&) = delete;

	/// MESSAGE THREAD. Take ownership of `d` and publish it; frees what was parked. A clear posts an EMPTY `SampleData`
	/// (no buffers), so it travels the same road as a load: null is "nothing posted", never "no sample".
	void post(SampleData* d);
	/// MESSAGE THREAD. Free what the audio thread has parked.
	void collect() noexcept;
	/// MESSAGE THREAD. The newest posted sample, or null (none, or an empty one).
	[[nodiscard]] const SampleData* current() const noexcept {
		return mirror_ != nullptr && !mirror_->empty() ? mirror_ : nullptr;
	}

	/// AUDIO THREAD, at the drain: take a pending sample into use, parking the one it replaces. Allocates nothing, frees
	/// nothing. If every parking place is full (the message thread has not collected for four posts), the pending one
	/// waits for a later drain.
	void adopt() noexcept;
	/// AUDIO THREAD: the sample in use, or null (none, or an empty one).
	[[nodiscard]] const SampleData* running() const noexcept {
		return running_ != nullptr && !running_->empty() ? running_ : nullptr;
	}

private:
	std::atomic<SampleData*> pending_ { nullptr };
	SampleData* running_ = nullptr; // the audio thread's
	std::array<std::atomic<SampleData*>, 4> retired_ {};
	SampleData* mirror_ = nullptr; // the message thread's: the newest posted (owned by pending_ or running_)
};

} // namespace feathers::fx::sampler
