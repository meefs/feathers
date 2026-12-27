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
#include "fx/pinwheel/pinwheel_pitch.h"
#include "fx/pinwheel/pinwheel_types.h"

#include <array>
#include <limits>
#include <cstdint>

namespace feathers::fx::pinwheel {

//--------------------------------------------------------------------------------------------------//
// THE EFFECTS — each its own small processor, fed its drive (the largest window of the rotors routed to it), its Depth //
// and its settings, inert at Depth 0 and at drive 0, so each can be reworked alone.                                     //
//--------------------------------------------------------------------------------------------------//

struct Svf {
	double ic1 = 0.0;
	double ic2 = 0.0;
};

struct FilterDoes {
	std::array<Svf, 2> svf {};
	std::array<Svf, 2> svf2 {}; ///< Slope 24's second stage
	double lastHz = 0.0; ///< the frequency the last sample was filtered at; 0 while bypassed (a seam)
	void reset() noexcept { svf = {}; svf2 = {}; lastHz = 0.0; }
	/// `octaves`: how far this sample's petal moves the cutoff (Depth x overall x shape, bipolar), both ears.
	void process(double& l, double& r, double octaves, FilterType type, double cutoffHz, float reso, double sampleRate,
	             float drive = 0.0f, bool steep = false) noexcept {
		processEars(l, r, octaves, octaves, type, cutoffHz, reso, sampleRate, drive, steep);
	}
	/// EACH EAR BY ITS OWN PETAL (a rotor's Spread): the left ear moved by `octaves`, the right by `octavesR`.
	void processEars(double& l, double& r, double octaves, double octavesR, FilterType type, double cutoffHz, float reso,
	                 double sampleRate, float drive = 0.0f, bool steep = false) noexcept;
};

/// GATE: the dip, with its Smooth's one-pole, Invert and Duck.
struct GateDoes {
	/// ONE EAR's DIP: its Smooth's drive, and Hold's.
	struct Ear {
		double smooth = 0.0; ///< the drive after Smooth
		double held = 0.0;   ///< Hold's drive: its deepest, held
		int holdLeft = 0;    ///< samples Hold still keeps it
	};
	std::array<Ear, 2> ears {};
	double lastGain = 1.0;  ///< the left ear's
	double lastGainR = 1.0; ///< the right ear's
	void reset() noexcept { ears = {}; lastGain = 1.0; lastGainR = 1.0; }
	void process(double& l, double& r, double shape, double depth, bool invert, float smoothing, float duck, double wind,
	             double sampleRate, float hold = 0.0f, float curve = 0.0f) noexcept {
		processEars(l, r, shape, shape, depth, invert, smoothing, duck, wind, sampleRate, hold, curve);
	}
	/// EACH EAR BY ITS OWN PETAL (a rotor's Spread): the left ear by `shape`, the right by `shapeR`.
	void processEars(double& l, double& r, double shape, double shapeR, double depth, bool invert, float smoothing, float duck,
	                 double wind, double sampleRate, float hold = 0.0f, float curve = 0.0f) noexcept;
};

struct PanDoes {
	double dir = 1.0; ///< which side this pass throws to; flipped on every leading edge
	bool covering = false;
	std::array<float, kHaasLine> lineL {}; ///< Haas: each ear's own recent past, after the throw
	std::array<float, kHaasLine> lineR {};
	int write = 0;
	double delay = 0.0; ///< Haas's delay in samples, gliding to the knob's
	double lastThrow = 0.0;
	double orbitSide = 0.0; ///< Orbit's side this sample (`orbitSideOf`), the engine's far-ear stage reads it; 0 otherwise
	void reset() noexcept {
		dir = 1.0;
		covering = false;
		lineL.fill(0.0f);
		lineR.fill(0.0f);
		write = 0;
		delay = 0.0;
		lastThrow = 0.0;
		orbitSide = 0.0;
	}
	/// `mode`: `PanMode` (Flip, Sweep, Orbit). `across`: where across its petal this sample is (0 leading .. 1 trailing),
	/// for a Sweep or an Orbit.
	void process(double& l, double& r, double shape, double depth, float spread, float width = 0.0f, int mode = 0,
	             double across = 0.5, float haas = 0.0f, double sampleRate = 48000.0) noexcept;
};

struct CrushDoes {
	int left = 0;
	double heldL = 0.0;
	double heldR = 0.0;
	uint64_t rng = 1;  ///< Jitter's stream, from the Seed (`Pinwheel::latchSeed`)
	int lastHold = 0;  ///< the last held sample's length (a seam)
	double toneL = 0.0; ///< Tone's one-pole
	double toneR = 0.0;
	// THE RIGHT EAR's OWN HOLD (a rotor's Spread puts its petals elsewhere): its count and its Jitter stream, seeded as the
	// left's, so ears under the same petal hold alike, to the bit.
	int leftR = 0;
	uint64_t rngR = 1;
	void seed(uint64_t s) noexcept { rng = s; rngR = s; }
	void reset() noexcept { left = 0; leftR = 0; heldL = heldR = 0.0; lastHold = 0; toneL = toneR = 0.0; }
	void process(double& l, double& r, double shape, double depth, float balance, float jitter = 0.0f, float tone = 1.0f,
	             double sampleRate = 48000.0, float fold = 0.0f, float mix = 1.0f) noexcept {
		processEars(l, r, shape, shape, depth, balance, jitter, tone, sampleRate, fold, mix);
	}
	/// EACH EAR BY ITS OWN PETAL: the left by `shape`, the right by `shapeR`.
	void processEars(double& l, double& r, double shape, double shapeR, double depth, float balance, float jitter, float tone,
	                 double sampleRate, float fold, float mix) noexcept;
};

struct RepeatDoes {
	std::array<float, kRepeatLine> lineL {};
	std::array<float, kRepeatLine> lineR {};
	int write = 0;
	int quiet = kRepeatLine; ///< samples since the line last took a sound
	/// ONE EAR's SLICE (a rotor's Spread puts its petals elsewhere, so its leading edges too): where it starts, how far in,
	/// and the loop now playing. Ears under the same petal step alike, to the bit.
	struct Ear {
		int start = 0;
		int t = 0;
		int slice = 1;
		bool covering = false;
		int loopNo = 0;   ///< the loop now playing, 0 the live pass
		int loopAt = 0;   ///< t at its start
		int loopLen = 1;  ///< its length in samples (the slice, or Stutter's shorter one, over the rate)
		int curSlice = 1; ///< how much of the slice it reads (Stutter's S_k)
		int prevSlice = 1;
	};
	std::array<Ear, 2> ears {};
	double lastRoll = 0.0; ///< the left ear's
	int lastLoop = 0;      ///< the left ear's: 0 the live pass, k the k-th repeat (a seam)
	void reset() noexcept;
	void process(double& l, double& r, double shape, int sliceSamples, double depth, double sampleRate, float decay = 0.0f,
	             float pitch = 0.0f, bool reverse = false, float stutter = 0.0f) noexcept {
		processEars(l, r, shape, shape, sliceSamples, depth, sampleRate, decay, pitch, reverse, stutter);
	}
	/// EACH EAR BY ITS OWN PETAL: the left by `shape`, the right by `shapeR`.
	void processEars(double& l, double& r, double shape, double shapeR, int sliceSamples, double depth, double sampleRate,
	                 float decay, float pitch, bool reverse, float stutter) noexcept;
	[[nodiscard]] bool holdsSound() const noexcept { return quiet < kRepeatLine; }
	[[nodiscard]] bool covering() const noexcept { return ears[0].covering || ears[1].covering; }
	[[nodiscard]] int startForTest() const noexcept { return ears[0].start; }
	[[nodiscard]] int writeForTest() const noexcept { return write; }
	[[nodiscard]] int sliceForTest() const noexcept { return ears[0].slice; }
	[[nodiscard]] double lastRollForTest() const noexcept { return lastRoll; }

private:
	/// ONE EAR's ROLL: `x` from its line by its slice; returns the roll, and the left ear's seams with it.
	double rollOf(Ear& e, const std::array<float, kRepeatLine>& line, double shape, int sliceSamples, double sampleRate,
	              float decay, float pitch, bool reverse, float stutter, bool left) noexcept;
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
		if (listensToNotes(target_)) {
			notes_.queue(in, count);
		}
	}
	void setTickPhase(int phase) noexcept { notes_.setTickPhase(phase); }

	/// THE MOD ROAD's TICK: the rotors are advanced (if they are not already) over the next kTickWindow samples, and those
	/// samples are the tick's window — the very ones the sound will be shaped by.
	void tick() noexcept;
	[[nodiscard]] float output(size_t o) const noexcept;
	/// THE OUTPUT AS AN EAR PAIR: a rotor's right ear its Spread's window; every other output the same in both ears.
	[[nodiscard]] device::EarPair outputPair(size_t o) const noexcept;
	/// **OUTPUT o AS A TICK WINDOW FOR THE POST-FX LANE** (`pinwheel_ops.cpp`): `out[phase + i]` is the output at the i-th
	/// sample the sound will read next, for the rest of the tick (`out[0 .. phase)`, already past, hold the first). The
	/// per-sample curve `renderWindow` gives the outer graph, from the same look-ahead, in the output's own reading (Spin
	/// -1..1, the rest 0..1). Off: flat at 0, the rest the rack publishes for a switched-off output.
	void sourceWindow(size_t o, int phase, float* out) noexcept;
	[[nodiscard]] bool renderWindow(size_t o, float* window, bool rightEar = false) const noexcept;

	[[nodiscard]] bool holdsTail() const noexcept;
	/// WHETHER SOMETHING CAN TURN A ROTOR WITHOUT SOUND (or one still coasts): the Clock's gusts with Gust up, a Breeze past
	/// the friction, a Drive, a Governor. While it can, the device stays awake on silence.
	[[nodiscard]] bool canTurn() const noexcept;

	/// ONE ROTOR: its speed in its Top's, its turns (modulo kThetaCycle), its Steps rung and the governor's target.
	struct RotorState {
		double s = 0.0;
		double theta = 0.0;
		int rung = 0;
		double target = -1.0;
		double turnHz = 0.0;
		double topHz = 1.0;
	};

	// TEST SEAMS — the quantities the laws are stated on.
	[[nodiscard]] const RotorState& rotorForTest(int k) const noexcept { return rotors_[static_cast<size_t>(k)]; }
	[[nodiscard]] double beatsHeadForTest() const noexcept { return beatsHead_; }
	[[nodiscard]] double driveForTest() const noexcept { return drive_; }
	[[nodiscard]] uint64_t gustsForTest() const noexcept { return gusts_; }
	[[nodiscard]] uint64_t hitsForTest() const noexcept { return hits_; }
	[[nodiscard]] uint64_t breathsForTest() const noexcept { return breaths_; }
	[[nodiscard]] int pendingForTest() const noexcept { return pending_; }
	[[nodiscard]] uint64_t advancedForTest() const noexcept { return advanced_; }
	/// THE LAST SOUNDED SAMPLE's rotor 1 turn (0..1), each rotor's turn fraction and window, each effect's drive there.
	[[nodiscard]] double lastTurnForTest() const noexcept { return lastTurn_; }
	[[nodiscard]] double lastAngleForTest(int k) const noexcept { return lastAngle_[static_cast<size_t>(k)]; }
	[[nodiscard]] double lastShapeForTest(int k) const noexcept { return lastShape_[static_cast<size_t>(k)]; }
	[[nodiscard]] double lastAcrossForTest(int k) const noexcept { return lastAcross_[static_cast<size_t>(k)]; }
	/// THE RIGHT EAR's WINDOW of rotor k at the last sample, and the shape each effect last acted by in each ear.
	[[nodiscard]] double lastShapeRForTest(int k) const noexcept { return lastShapeR_[static_cast<size_t>(k)]; }
	[[nodiscard]] double lastDriveRForTest(Effect e) const noexcept { return lastDriveR_[static_cast<size_t>(e)]; }
	[[nodiscard]] const GateDoes& gateDoesForTest() const noexcept { return gate_; }
	[[nodiscard]] const PanDoes& panForTest() const noexcept { return pan_; }
	[[nodiscard]] double bypassForTest() const noexcept { return bypass_; }
	/// THE LAST GUST's TORQUE, and rotor 1's speed right after the step that took it.
	[[nodiscard]] double lastKickForTest() const noexcept { return lastKick_; }
	[[nodiscard]] double kickedSpeedForTest() const noexcept { return kickedSpeed_; }
	/// ORBIT's far ear this sample: its delay in samples (0 when the source is centred).
	[[nodiscard]] double lastOrbitItdForTest() const noexcept { return lastOrbitItd_; }
	[[nodiscard]] double lastPassHzForTest(int k) const noexcept { return lastPassHz_[static_cast<size_t>(k)]; }
	[[nodiscard]] double lastDriveForTest(Effect e) const noexcept { return lastDrive_[static_cast<size_t>(e)]; }
	[[nodiscard]] const FilterDoes& filterForTest() const noexcept { return filter_; }
	[[nodiscard]] const GateDoes& gateForTest() const noexcept { return gate_; }
	/// THE CROWN's EAR, the rate the crown turns at, and its window on the last sample the sound read.
	[[nodiscard]] const PitchFollower& earForTest() const noexcept { return ear_; }
	[[nodiscard]] double crownHzForTest() const noexcept { return crownHz_; }
	[[nodiscard]] double crownFadeForTest() const noexcept { return crownFade_; }
	/// THE GLIDED PITCH, log2 Hz, as the crown and Track read it at the rotors' head; and whether one has been heard.
	[[nodiscard]] double glideLog2ForTest() const noexcept { return glideLog2_; }
	[[nodiscard]] bool glideHeldForTest() const noexcept { return glideHeld_; }
	/// THE PITCH THE CROWN AND TRACK = PITCH READ: the ear's own with the Glide off (bit for bit), the glided one with it on.
	[[nodiscard]] double heardHz() const noexcept;
	[[nodiscard]] double lastCrownForTest() const noexcept { return lastCrown_; }
	[[nodiscard]] double lastCrownAngleForTest() const noexcept { return lastCrownAngle_; }
	[[nodiscard]] double lastCrownConfidenceForTest() const noexcept { return lastCrownConfidence_; }
	[[nodiscard]] double lastCrownFadeForTest() const noexcept { return lastCrownFade_; }
	[[nodiscard]] double lastCrownGainForTest() const noexcept { return lastCrownGain_; }
	/// HOW MANY RETRIGGERS HAVE LANDED, and each rotor's effective angle (0..1) on the sample the last one did.
	[[nodiscard]] uint32_t retrigsForTest() const noexcept { return retrigs_; }
	[[nodiscard]] double retrigAngleForTest(int k) const noexcept { return retrigAngles_[static_cast<size_t>(k)]; }
	/// FROM THE LAST RETRIGGER's SAMPLE ON (index 0 is that sample), each rotor's speed and the drive the law saw: the first
	/// kRetrigTrace computed samples, so a test can restate the law from there one sample at a time.
	static constexpr int kRetrigTrace = 256;
	[[nodiscard]] int retrigTracedForTest() const noexcept { return traced_; }
	[[nodiscard]] double retrigSpeedForTest(int n, int k) const noexcept {
		return traceSpeed_[static_cast<size_t>(n)][static_cast<size_t>(k)];
	}
	[[nodiscard]] double retrigDriveForTest(int n) const noexcept { return traceDrive_[static_cast<size_t>(n)]; }
	[[nodiscard]] double retrigKickForTest(int n) const noexcept { return traceKick_[static_cast<size_t>(n)]; }
	[[nodiscard]] const CrushDoes& crushForTest() const noexcept { return crush_; }
	[[nodiscard]] uint64_t effectRunsForTest(Effect e) const noexcept { return effectRuns_[static_cast<size_t>(e)]; }
	[[nodiscard]] const RepeatDoes& repeatForTest() const noexcept { return repeat_; }
	[[nodiscard]] const Petal& petalForTest(int k, int j) const noexcept { return petals_[static_cast<size_t>(k)][static_cast<size_t>(j)]; }

private:
	/// ONE SAMPLE OF THE ROTORS, computed ahead of the sound.
	struct Ahead {
		std::array<float, kRotors> window {}; ///< each rotor's petal window, 0 off (the left ear's)
		std::array<float, kRotors> windowR {}; ///< the right ear's: its petals Spread x a petal on (the left's at Spread 0)
		std::array<float, kRotors> passHz {}; ///< each ring's petal passes a second
		std::array<float, kRotors> angle {};  ///< each ring's turn fraction, 0..1
		std::array<float, kRotors> across {}; ///< where across the petal giving its window, 0 leading .. 1 trailing
		float spin = 0.0f;                    ///< sin(2 pi rotor 1's turn)
		float speed = 0.0f;                   ///< rotor 1's, in its Top's
		float turn = 0.0f;                    ///< rotor 1's turn, 0..1
		float crown = 0.0f;                   ///< the crown's window, 0 off
		float crownAngle = 0.0f;              ///< the crown's turn, 0..1
		float crownConfidence = 0.0f;         ///< the ear's confidence it was made with
		float crownFade = 1.0f;               ///< 1, falling to 0 as the crown nears Nyquist (`crownNyquistFadeOf`)
	};
	static constexpr int kRing = 4096;
	static constexpr int kMonoChunk = 256;

	struct RotorLaw {
		double mass = 0.5;
		double c = 0.5;
		double topHz = 8.0;
	};

	void advance(int n) noexcept;
	/// HOW A CLUTCHED ROTOR IS PULLED: its clutch (0 none), and Ratio x rotor 1's turns and turn rate.
	struct Coupling {
		double clutch = 0.0;
		double theta = 0.0;
		double turnHz = 0.0;
	};
	void stepRotor(RotorState& r, const RotorSettings& rs, const RotorLaw& law, double drive, double kick,
	               const Coupling& couple) noexcept;
	void processFrames(float* left, float* right, int frames) noexcept;
	void publish() noexcept;
	[[nodiscard]] double nextUnit() noexcept;
	[[nodiscard]] double nextNoise() noexcept;
	void kick() noexcept;
	void latchSeed() noexcept;
	[[nodiscard]] double secondsPerBeat() const noexcept {
		return clock_.haveTempo() ? clock_.secondsPerBeat : kFallbackSecondsPerBeat;
	}
	[[nodiscard]] RotorLaw lawOf(int k) const noexcept;
	[[nodiscard]] float readLine(const std::array<float, kLineSamples>& line, double delay) const noexcept;

	Settings target_ {};
	double sampleRate_ = 48000.0;
	device::ReadingsSink sink_ {};
	device::TransportClock clock_ {};
	NoteOnsets notes_ {};
	int key_ = -1;

	// THE ROTORS.
	std::array<RotorState, kRotors> rotors_ {};
	std::array<std::array<Petal, kPetalsMax>, kRotors> petals_ {};
	double beatsHead_ = 0.0;
	double drive_ = 0.0;
	double turb_ = 0.0;
	double turbTo_ = 0.0;
	int turbLeft_ = 0;
	double pendingGust_ = 0.0;
	std::array<Ahead, kRing> ring_ {};
	int read_ = 0;
	int pending_ = 0;
	uint64_t advanced_ = 0;
	// THE CROWN: the ear on the sound, and the crown's own turn.
	PitchFollower ear_ {};
	double crownTheta_ = 0.0;
	double crownHz_ = 0.0;
	double crownFade_ = 1.0;     ///< the Nyquist fade, smoothed (held while nothing is heard)
	double crownFadeStep_ = 1.0; ///< its one-pole's step a sample
	double glideLog2_ = 0.0;     ///< the glided pitch, log2 Hz (held while nothing is heard)
	bool glideHeld_ = false;     ///< a pitch has been heard: the glide starts there rather than sliding up from nothing
	double glideStep_ = 1.0;     ///< the one-pole's step a sample, at glideFor_
	float glideFor_ = std::numeric_limits<float>::quiet_NaN();
	void stepGlide() noexcept;
	double lastCrown_ = 0.0;
	double lastCrownAngle_ = 0.0;
	double lastCrownConfidence_ = 0.0;
	double lastCrownFade_ = 1.0;
	double lastCrownGain_ = 1.0;
	[[nodiscard]] bool earNeeded() const noexcept;
	// RETRIG: a note's reset, waiting for the rotors' next sample; the crossfade from the old pattern.
	bool pendingRetrig_ = false;
	int fadeLeft_ = 0;
	int fadeLength_ = 1;
	std::array<double, kRotors> fadeTheta_ {}; ///< the old pattern's effective turns, running on beneath the new
	std::array<double, kRotors> fadeHz_ {}; ///< Restart: the speed the old pattern runs on at (it had, not the new rest)
	bool fadeRestart_ = false;
	int traced_ = 0;
	std::array<std::array<double, kRotors>, kRetrigTrace> traceSpeed_ {};
	std::array<double, kRetrigTrace> traceDrive_ {};
	std::array<double, kRetrigTrace> traceKick_ {};
	uint32_t retrigs_ = 0;
	std::array<double, kRotors> retrigAngles_ {};
	std::array<std::array<float, device::kTickWindow>, static_cast<size_t>(Out::kCount)> window_ {};
	/// EACH ROTOR OUTPUT's RIGHT EAR over the tick (its petals Spread x a petal on); the left's at Spread 0.
	std::array<std::array<float, device::kTickWindow>, kRotors> windowR_ {};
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

	// THE EFFECTS, one each.
	RepeatDoes repeat_ {};
	CrushDoes crush_ {};
	FilterDoes filter_ {};
	PanDoes pan_ {};
	GateDoes gate_ {};
	std::array<uint64_t, kEffects> effectRuns_ {};
	std::array<float, kRotors> prevShape_ {};
	std::array<double, kRotors> breath_ {};
	std::array<double, kRotors> breathDecay_ {};
	uint64_t breaths_ = 0;
	Svf airSvf_ {};

	// THE SCOPE: each rotor's window, peak-decimated over the last bar.
	std::array<std::array<float, kScopePoints>, kRotors> scope_ {};
	std::array<float, kRotors> scopePeak_ {};
	size_t scopeHead_ = 0;
	int scopeLeft_ = 0;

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
	/// THE DEVICE's OWN BYPASS (Enabled): 0 engaged .. 1 the sound itself, ramped over kBypassSeconds. The rack calls this
	/// device's audio whatever Enabled says (its Post-FX lane keeps its tail), so Off is honoured here.
	double bypass_ = 0.0;
	double lastKick_ = 0.0;
	double kickedSpeed_ = 0.0;
	/// ORBIT's FAR EAR: the head's shadow, a one-pole per ear (run while the Pan is in Orbit), and the interaural delay's
	/// most, in samples.
	std::array<double, 2> shadow_ {};
	double shadowStep_ = 0.0;
	double itdMax_ = 0.0;
	double lastOrbitItd_ = 0.0;
	double bypassStep_ = 1.0;
	std::array<float, kMonoChunk> monoRight_ {};
	uint64_t quiet_ = 0;
	uint64_t quietLimit_ = 1;
	double lastTurn_ = 0.0;
	std::array<double, kRotors> lastShape_ {};
	std::array<double, kRotors> lastAcross_ {};
	std::array<double, kRotors> lastShapeR_ {};
	std::array<double, kEffects> lastDriveR_ {};
	std::array<double, kRotors> lastAngle_ {};
	std::array<double, kRotors> lastPassHz_ {};
	std::array<double, kEffects> lastDrive_ {};
};

} // namespace feathers::fx::pinwheel
