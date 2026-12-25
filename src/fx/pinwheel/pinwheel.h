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
#include "fx/pinwheel/pinwheel_types.h"

#include <array>
#include <cstdint>

namespace feathers::fx::pinwheel {

//--------------------------------------------------------------------------------------------------//
// WHAT A PETAL DOES — each its own small processor, fed the petal's shape and the spinner's settings, inert at Depth 0  //
// and at shape 0, so each can be reworked alone.                                                                       //
//--------------------------------------------------------------------------------------------------//

struct Svf {
	double ic1 = 0.0;
	double ic2 = 0.0;
};

struct FilterDoes {
	std::array<Svf, 2> svf {};
	void reset() noexcept { svf = {}; }
	void process(double& l, double& r, double shape, const SpinnerSettings& s, const Settings& all, double sampleRate) noexcept;
};

struct PanDoes {
	double dir = 1.0;    ///< which side this pass throws to; flipped on every leading edge
	bool covering = false;
	void reset() noexcept { dir = 1.0; covering = false; }
	void process(double& l, double& r, double shape, const SpinnerSettings& s, const Settings& all) noexcept;
};

struct CrushDoes {
	int left = 0;
	double heldL = 0.0;
	double heldR = 0.0;
	void reset() noexcept { left = 0; heldL = heldR = 0.0; }
	void process(double& l, double& r, double shape, const SpinnerSettings& s, const Settings& all) noexcept;
};

struct RepeatDoes {
	std::array<float, kRepeatLine> lineL {};
	std::array<float, kRepeatLine> lineR {};
	int write = 0;
	int start = 0;
	int t = 0;
	int slice = 1;
	bool covering = false;
	int quiet = kRepeatLine; ///< samples since the line last took a sound
	void reset() noexcept;
	void process(double& l, double& r, double shape, int sliceSamples, const SpinnerSettings& s, double sampleRate) noexcept;
	[[nodiscard]] bool holdsSound() const noexcept { return quiet < kRepeatLine; }
	[[nodiscard]] int startForTest() const noexcept { return start; }
	[[nodiscard]] int writeForTest() const noexcept { return write; }
	[[nodiscard]] int sliceForTest() const noexcept { return slice; }
	/// THE ROLL the last sample read (left), before it was blended with the sound.
	[[nodiscard]] double lastRollForTest() const noexcept { return lastRoll; }
	double lastRoll = 0.0;
};

class Pinwheel {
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

	/// THE MOD ROAD's TICK: the rotors are advanced (if they are not already) over the next kTickWindow samples, and those
	/// samples are the tick's window — the very ones the sound will be shaped by.
	void tick() noexcept;
	[[nodiscard]] float output(size_t o) const noexcept;
	[[nodiscard]] bool renderWindow(size_t o, float* window) const noexcept;

	[[nodiscard]] bool holdsTail() const noexcept;

	/// ONE ROTOR: its speed in its Top's, its turns (modulo kThetaCycle), its Steps rung and the governor's target.
	struct RotorState {
		double s = 0.0;
		double theta = 0.0;
		int rung = 0;
		double target = -1.0;
		double turnHz = 0.0;
	};

	// TEST SEAMS — the quantities the laws are stated on.
	[[nodiscard]] const RotorState& mainForTest() const noexcept { return main_; }
	[[nodiscard]] const RotorState& freeForTest(int k) const noexcept { return free_[static_cast<size_t>(k)]; }
	[[nodiscard]] double beatsHeadForTest() const noexcept { return beatsHead_; }
	[[nodiscard]] double driveForTest() const noexcept { return drive_; }
	[[nodiscard]] uint64_t gustsForTest() const noexcept { return gusts_; }
	[[nodiscard]] uint64_t hitsForTest() const noexcept { return hits_; }
	[[nodiscard]] uint64_t breathsForTest() const noexcept { return breaths_; }
	[[nodiscard]] int pendingForTest() const noexcept { return pending_; }
	[[nodiscard]] uint64_t advancedForTest() const noexcept { return advanced_; }
	/// THE LAST SOUNDED SAMPLE's main turn (0..1) and each spinner's shape there.
	[[nodiscard]] double lastTurnForTest() const noexcept { return lastTurn_; }
	[[nodiscard]] double lastShapeForTest(int k) const noexcept { return lastShape_[static_cast<size_t>(k)]; }
	[[nodiscard]] double lastPhaseForTest(int k) const noexcept { return lastPhase_[static_cast<size_t>(k)]; }
	[[nodiscard]] double lastPassHzForTest(int k) const noexcept { return lastPassHz_[static_cast<size_t>(k)]; }
	[[nodiscard]] const RepeatDoes& repeatForTest(int k) const noexcept { return repeat_[static_cast<size_t>(k)]; }

private:
	/// ONE SAMPLE OF THE ROTORS, computed ahead of the sound.
	struct Ahead {
		std::array<float, kSpinners> shape {};  ///< each petal window, 0 open .. 1 acting
		std::array<float, kSpinners> passHz {}; ///< each ring's petal passes a second
		std::array<float, kSpinners> phase {};  ///< each ring's pass phase, 0..1
		float spin = 0.0f;                      ///< sin(2 pi main turn)
		float speed = 0.0f;                     ///< the main rotor's, in Top's
		float turn = 0.0f;                      ///< the main turn, 0..1
	};
	static constexpr int kRing = 4096;
	static constexpr int kMonoChunk = 256;

	struct RotorLaw {
		double mass = 0.5;
		double c = 0.5;
		double topHz = 8.0;
	};

	void advance(int n) noexcept;
	void stepRotor(RotorState& r, const RotorLaw& law, double drive, double kick) noexcept;
	void processFrames(float* left, float* right, int frames) noexcept;
	void publish() noexcept;
	[[nodiscard]] double nextUnit() noexcept;
	[[nodiscard]] double nextNoise() noexcept;
	void kick() noexcept;
	void latchSeed() noexcept;
	[[nodiscard]] double secondsPerBeat() const noexcept {
		return clock_.haveTempo() ? clock_.secondsPerBeat : kFallbackSecondsPerBeat;
	}
	[[nodiscard]] RotorLaw mainLaw() const noexcept;
	[[nodiscard]] RotorLaw freeLaw(int k) const noexcept;
	[[nodiscard]] float readLine(const std::array<float, kLineSamples>& line, double delay) const noexcept;

	Settings target_ {};
	double sampleRate_ = 48000.0;
	device::ReadingsSink sink_ {};
	device::TransportClock clock_ {};
	NoteOnsets notes_ {};
	int key_ = -1;

	// THE ROTORS.
	RotorState main_ {};
	std::array<RotorState, kSpinners> free_ {};
	double beatsHead_ = 0.0; ///< the song's beat at the ring's head (the next sample to be computed)
	double drive_ = 0.0;
	double turb_ = 0.0;
	double turbTo_ = 0.0;
	int turbLeft_ = 0;
	double pendingGust_ = 0.0; ///< the next gust's torque impulse, each rotor kicked by it over its own Mass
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

	// THE SPINNERS' PROCESSORS, each its own state, so switching Does never allocates.
	std::array<FilterDoes, kSpinners> filter_ {};
	std::array<PanDoes, kSpinners> pan_ {};
	std::array<CrushDoes, kSpinners> crush_ {};
	std::array<RepeatDoes, kSpinners> repeat_ {};
	std::array<float, kSpinners> prevShape_ {};
	std::array<double, kSpinners> breath_ {};
	std::array<double, kSpinners> breathDecay_ {};
	uint64_t breaths_ = 0;
	Svf airSvf_ {};

	// AROUND YOU.
	std::array<float, kLineSamples> lineL_ {};
	std::array<float, kLineSamples> lineR_ {};
	int lineAt_ = 0;
	int lineQuiet_ = kLineSamples;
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
	double lastTurn_ = 0.0;
	std::array<double, kSpinners> lastShape_ {};
	std::array<double, kSpinners> lastPhase_ {};
	std::array<double, kSpinners> lastPassHz_ {};
};

} // namespace feathers::fx::pinwheel
