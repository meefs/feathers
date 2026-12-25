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

#include "device/tick_window.h"
#include "dsp/random_events.h"
#include "fx/dyn/meter_ramp.h"
#include "fx/note_onsets.h"
#include "fx/windmill/windmill_types.h"

#include <array>
#include <cstdint>

namespace feathers::fx::windmill {

class Windmill {
public:
	void prepare(double sampleRate) noexcept;
	void reset() noexcept;

	void setTarget(const Settings& settings) noexcept { target_ = settings; }
	[[nodiscard]] const Settings& target() const noexcept { return target_; }

	void processStereo(float* left, float* right, int frames) noexcept;
	void processMono(float* mono, int frames) noexcept;

	void setReadingsSink(const device::ReadingsSink& sink) noexcept { sink_ = sink; }
	void setTransportClock(const device::TransportClock& clock) noexcept;
	void queueNotes(const device::NoteEvent* in, size_t count) noexcept {
		if (target_.feedNotes || target_.track) {
			notes_.queue(in, count);
		}
	}
	void setTickPhase(int phase) noexcept { notes_.setTickPhase(phase); }

	/// THE MOD ROAD's TICK: the rotor is advanced (if it is not already) over the next kTickWindow samples, and those
	/// samples are the tick's window — the very ones the sound will be cut by.
	void tick() noexcept;
	[[nodiscard]] float output(size_t o) const noexcept;
	[[nodiscard]] bool renderWindow(size_t o, float* window) const noexcept;

	[[nodiscard]] bool holdsTail() const noexcept;

	// TEST SEAMS — the quantities the laws are stated on.
	[[nodiscard]] double speedForTest() const noexcept { return s_; }
	[[nodiscard]] double passPhaseForTest() const noexcept { return passFrac_; }
	[[nodiscard]] double turnForTest() const noexcept { return turn_; }
	[[nodiscard]] double beatsHeadForTest() const noexcept { return beatsHead_; }
	[[nodiscard]] int rungForTest() const noexcept { return rung_; }
	[[nodiscard]] double driveForTest() const noexcept { return drive_; }
	[[nodiscard]] double envelopeForTest() const noexcept { return env_; }
	[[nodiscard]] uint64_t gustsForTest() const noexcept { return gusts_; }
	[[nodiscard]] uint64_t hitsForTest() const noexcept { return hits_; }
	[[nodiscard]] uint64_t clicksForTest() const noexcept { return clicks_; }
	[[nodiscard]] int pendingForTest() const noexcept { return pending_; }
	[[nodiscard]] uint64_t advancedForTest() const noexcept { return advanced_; }
	/// THE SHAPE THE LAST SOUNDED SAMPLE WAS CUT BY, and its speed.
	[[nodiscard]] double lastShapeForTest() const noexcept { return lastShape_; }
	[[nodiscard]] double lastPassHzForTest() const noexcept { return lastPassHz_; }
	[[nodiscard]] double lastTurnForTest() const noexcept { return lastTurn_; }
	[[nodiscard]] double lastSpeedForTest() const noexcept { return lastSpeed_; }

private:
	/// ONE SAMPLE OF THE ROTOR, computed ahead of the sound.
	struct Ahead {
		float shape = 0.0f;   ///< the sail's shape, 0 open .. 1 covering
		float spin = 0.0f;    ///< sin(2 pi pass phase)
		float speed = 0.0f;   ///< s, in Top's
		float passFrac = 0.0f;
		float turnFrac = 0.0f;
		float passHz = 0.0f;
	};
	static constexpr int kRing = 4096;
	static constexpr int kMonoChunk = 256;
	struct Svf {
		double ic1 = 0.0;
		double ic2 = 0.0;
	};

	void advance(int n) noexcept;
	void processFrames(float* left, float* right, int frames, bool mono) noexcept;
	void publish() noexcept;
	[[nodiscard]] double nextUnit() noexcept;
	[[nodiscard]] double nextNoise() noexcept;
	void kick() noexcept;
	void latchSeed() noexcept;
	[[nodiscard]] double secondsPerBeat() const noexcept {
		return clock_.haveTempo() ? clock_.secondsPerBeat : kFallbackSecondsPerBeat;
	}
	[[nodiscard]] float readLine(const std::array<float, kLineSamples>& line, double delay) const noexcept;

	Settings target_ {};
	double sampleRate_ = 48000.0;
	device::ReadingsSink sink_ {};
	device::TransportClock clock_ {};
	NoteOnsets notes_ {};
	int key_ = -1;

	// THE ROTOR.
	double s_ = 0.0;         ///< speed, in Top's
	double passFrac_ = 0.0;  ///< 0..1 of a sail pass
	double turn_ = 0.0;      ///< 0..1 of a turn
	double beatsHead_ = 0.0; ///< the song's beat at the ring's head (the next sample to be computed)
	double drive_ = 0.0;     ///< the wind, as of the last sample computed
	double turb_ = 0.0;
	double turbTo_ = 0.0;
	int turbLeft_ = 0;
	int rung_ = 0;
	double pendingKick_ = 0.0;
	double targetSpeed_ = -1.0;
	std::array<Ahead, kRing> ring_ {};
	int read_ = 0;
	int pending_ = 0;
	uint64_t advanced_ = 0;
	std::array<std::array<float, device::kTickWindow>, static_cast<size_t>(Out::kCount)> window_ {};
	bool windowed_ = false;

	// THE SOUND's WIND AND HITS.
	double env_ = 0.0;
	double envUp_ = 0.0;
	double envDown_ = 0.0;
	double onsetLowL_ = 0.0, onsetLowR_ = 0.0;
	double onsetHighPassStep_ = 0.0;
	float onsetFast_ = 0.0f, onsetSlow_ = 0.0f;
	double fastUp_ = 0.0, fastDown_ = 0.0, slowStep_ = 0.0, slowFall_ = 0.0;
	bool armed_ = true;
	uint64_t sinceHit_ = 0;
	uint64_t minHitSamples_ = 1;
	uint64_t hits_ = 0;
	uint64_t gusts_ = 0;
	mod::TrigEdge trigEdge_ {};
	double beats_ = 0.0;
	int64_t lastStep_ = INT64_MIN;
	int clockRate_ = -1;
	dsp::RandomEvents poisson_ {};

	// THE SAILS' SOUND.
	std::array<Svf, 2> shadeSvf_ {};
	std::array<float, kLineSamples> lineL_ {};
	std::array<float, kLineSamples> lineR_ {};
	int lineAt_ = 0;
	int lineQuiet_ = kLineSamples;
	std::array<double, 2> shadow_ {};
	double shadowStep_ = 0.0;
	Svf whooshSvf_ {};
	Svf groanSvf_ {};
	// A CREAK's KNOCK: a decaying rotation.
	double knockRe_ = 0.0, knockIm_ = 0.0, knockCr_ = 1.0, knockCi_ = 0.0;
	bool knockOn_ = false;
	int lastTooth_ = -1;
	uint64_t clicks_ = 0;
	uint64_t rng_ = 1;
	uint64_t noiseRng_ = 1;
	int seedLatched_ = -1;

	// THE MIX.
	fx::WetHighpass hp_ {};
	bool subThru_ = false;
	dyn::LinearRamp mix_;
	std::array<float, kMonoChunk> monoRight_ {};
	uint64_t quiet_ = 0;
	uint64_t quietLimit_ = 1;
	double lastShape_ = 0.0;
	double lastPassHz_ = 0.0;
	double lastTurn_ = 0.0;
	double lastSpeed_ = 0.0;
};

} // namespace feathers::fx::windmill
