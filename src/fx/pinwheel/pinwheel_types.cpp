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


#include "fx/pinwheel/pinwheel_types.h"

#include <algorithm>
#include <cmath>

namespace feathers::fx::pinwheel {

namespace {

float coerce(const device::ParamDesc& desc, float value) {
	if (!std::isfinite(value)) {
		return static_cast<float>(desc.def);
	}
	const float clamped = device::coerceControl(desc, value);
	return desc.stepped ? static_cast<float>(std::lround(clamped)) : clamped;
}

float defOf(int p) {
	return p == kNoParam ? 0.0f : static_cast<float>(kParamDescs[static_cast<size_t>(p)].def);
}

constexpr std::array<RField, 5> kSymFields { RField::SymWidth, RField::SymEdge, RField::SymPhase, RField::SymAsym,
	                                         RField::SymTwist };

} // namespace

RotorSettings rotorDefaults(int rotor) {
	const auto d = [&](RField f) { return defOf(rotorParamIndex(rotor, f)); };
	RotorSettings s;
	s.on = d(RField::On) >= 0.5f;
	s.clutch = rotor == 0 ? 0.0f : d(RField::Clutch);
	s.ratio = rotor == 0 ? kRatioOne : static_cast<int>(std::lround(d(RField::Ratio)));
	s.mass = d(RField::Mass);
	s.drag = d(RField::Drag);
	s.topRate = d(RField::Top);
	s.track = std::clamp(static_cast<int>(std::lround(d(RField::Track))), 0, 2);
	s.drive = d(RField::Drive) >= 0.5f;
	s.governor = d(RField::Governor);
	s.steps = d(RField::Steps) >= 0.5f;
	s.petals = static_cast<int>(std::lround(d(RField::Petals)));
	s.width = d(RField::Width);
	s.edge = d(RField::Edge);
	s.symZone = static_cast<int>(std::lround(d(RField::SymZone)));
	for (size_t z = 0; z < kSymFields.size(); ++z) {
		s.sym[z] = d(kSymFields[z]);
	}
	s.spread = d(RField::Spread);
	return s;
}

EffectSettings effectDefaults(Effect effect) {
	const EffectParams& p = kEffectParams[static_cast<size_t>(effect)];
	EffectSettings s;
	s.depth = defOf(static_cast<int>(p.depth));
	for (size_t i = 0; i < kEffectSettings; ++i) {
		s.v[i] = defOf(p.setting[i]);
	}
	for (int k = 0; k < kRotors; ++k) {
		s.route[static_cast<size_t>(k)] = defOf(static_cast<int>(effectRoute(effect, k))) >= 0.5f;
	}
	return s;
}

Row rowOf(const State& state) {
	Row row {};
	const Settings& s = state.settings;
	const auto put = [&](int p, float v) {
		if (p != kNoParam) {
			row[static_cast<size_t>(p)] = v;
		}
	};
	const auto putP = [&](Param p, float v) { put(static_cast<int>(p), v); };
	const auto on = [](bool b) { return b ? 1.0f : 0.0f; };
	putP(Param::Enabled, on(s.enabled));
	putP(Param::FeedHits, on(s.feedHits));
	putP(Param::FeedClock, on(s.feedClock));
	putP(Param::FeedNotes, on(s.feedNotes));
	putP(Param::Rate, static_cast<float>(s.rate));
	putP(Param::Poisson, on(s.poisson));
	putP(Param::Trig, s.trig);
	putP(Param::Wind, s.wind);
	putP(Param::Gust, s.gust);
	putP(Param::Breeze, s.breeze);
	putP(Param::Depth, s.depth);
	putP(Param::Brake, on(s.brake));
	putP(Param::BrakeTime, s.brakeTime);
	putP(Param::Retrig, on(s.retrig));
	putP(Param::RetrigMode, static_cast<float>(s.retrigMode));
	putP(Param::Phase, s.phase);
	putP(Param::CrownOn, on(s.crownOn));
	putP(Param::CrownNum, static_cast<float>(s.crownNum));
	putP(Param::CrownDen, static_cast<float>(s.crownDen));
	putP(Param::CrownDepth, s.crownDepth);
	putP(Param::CrownGlide, s.crownGlide);
	for (int k = 0; k < kRotors; ++k) {
		const RotorSettings& r = s.rotors[static_cast<size_t>(k)];
		const auto f = [&](RField field, float v) { put(rotorParamIndex(k, field), v); };
		f(RField::On, on(r.on));
		f(RField::Clutch, r.clutch);
		f(RField::Ratio, static_cast<float>(r.ratio));
		f(RField::Mass, r.mass);
		f(RField::Drag, r.drag);
		f(RField::Top, r.topRate);
		f(RField::Track, static_cast<float>(r.track));
		f(RField::Drive, on(r.drive));
		f(RField::Governor, r.governor);
		f(RField::Steps, on(r.steps));
		f(RField::Petals, static_cast<float>(r.petals));
		f(RField::Width, r.width);
		f(RField::Edge, r.edge);
		f(RField::SymZone, static_cast<float>(r.symZone));
		for (size_t z = 0; z < kSymFields.size(); ++z) {
			f(kSymFields[z], r.sym[z]);
		}
		f(RField::Spread, r.spread);
	}
	for (int e = 0; e < kEffects; ++e) {
		const EffectParams& p = kEffectParams[static_cast<size_t>(e)];
		const EffectSettings& x = s.effects[static_cast<size_t>(e)];
		putP(p.depth, x.depth);
		for (size_t i = 0; i < kEffectSettings; ++i) {
			put(p.setting[i], x.v[i]);
		}
		for (int k = 0; k < kRotors; ++k) {
			putP(effectRoute(static_cast<Effect>(e), k), on(x.route[static_cast<size_t>(k)]));
		}
	}
	putP(Param::Doppler, s.doppler);
	putP(Param::Air, s.air);
	putP(Param::HpWet, s.hpWet);
	putP(Param::SubThru, on(s.subThru));
	putP(Param::Mix, s.mix);
	putP(Param::Dub, on(s.dub));
	putP(Param::Seed, static_cast<float>(s.seed));
	return row;
}

State stateOf(const Row& row, size_t fieldsPresent) {
	State out {};
	const auto read = [&](int p) {
		if (p == kNoParam) {
			return 0.0f;
		}
		const auto i = static_cast<size_t>(p);
		const device::ParamDesc& d = kParamDescs[i];
		return i < fieldsPresent ? coerce(d, row[i]) : static_cast<float>(d.def);
	};
	const auto readP = [&](Param p) { return read(static_cast<int>(p)); };
	const auto readOn = [&](Param p) { return readP(p) >= 0.5f; };
	Settings& s = out.settings;
	s.enabled = readOn(Param::Enabled);
	s.feedHits = readOn(Param::FeedHits);
	s.feedClock = readOn(Param::FeedClock);
	s.feedNotes = readOn(Param::FeedNotes);
	s.rate = std::clamp(static_cast<int>(std::lround(readP(Param::Rate))), 0, static_cast<int>(device::kDivisionCount) - 1);
	s.poisson = readOn(Param::Poisson);
	s.trig = readP(Param::Trig);
	s.wind = readP(Param::Wind);
	s.gust = readP(Param::Gust);
	s.breeze = readP(Param::Breeze);
	s.depth = readP(Param::Depth);
	s.brake = readOn(Param::Brake);
	s.brakeTime = readP(Param::BrakeTime);
	s.retrig = readOn(Param::Retrig);
	s.retrigMode = std::clamp(static_cast<int>(std::lround(readP(Param::RetrigMode))), 0, static_cast<int>(RetrigMode::kCount) - 1);
	s.phase = readP(Param::Phase);
	s.crownOn = readOn(Param::CrownOn);
	s.crownNum = std::clamp(static_cast<int>(std::lround(readP(Param::CrownNum))), 1, static_cast<int>(kCrownRatioMax));
	s.crownDen = std::clamp(static_cast<int>(std::lround(readP(Param::CrownDen))), 1, static_cast<int>(kCrownRatioMax));
	s.crownDepth = readP(Param::CrownDepth);
	s.crownGlide = readP(Param::CrownGlide);
	for (int k = 0; k < kRotors; ++k) {
		RotorSettings& r = s.rotors[static_cast<size_t>(k)];
		const auto f = [&](RField field) { return read(rotorParamIndex(k, field)); };
		const auto fi = [&](RField field) { return static_cast<int>(std::lround(f(field))); };
		r.on = f(RField::On) >= 0.5f;
		r.clutch = k == 0 ? 0.0f : f(RField::Clutch);
		r.ratio = k == 0 ? kRatioOne : std::clamp(fi(RField::Ratio), 0, static_cast<int>(kRatios.size()) - 1);
		r.mass = f(RField::Mass);
		r.drag = f(RField::Drag);
		r.topRate = f(RField::Top);
		r.track = std::clamp(static_cast<int>(std::lround(f(RField::Track))), 0, 2);
		r.drive = f(RField::Drive) >= 0.5f;
		r.governor = f(RField::Governor);
		r.steps = f(RField::Steps) >= 0.5f;
		r.petals = std::clamp(fi(RField::Petals), kPetalsMin, kPetalsMax);
		r.width = f(RField::Width);
		r.edge = f(RField::Edge);
		r.symZone = std::clamp(fi(RField::SymZone), 0, static_cast<int>(SymZone::kCount) - 1);
		for (size_t z = 0; z < kSymFields.size(); ++z) {
			r.sym[z] = f(kSymFields[z]);
		}
		r.spread = std::clamp(f(RField::Spread), 0.0f, 1.0f);
	}
	for (int e = 0; e < kEffects; ++e) {
		const EffectParams& p = kEffectParams[static_cast<size_t>(e)];
		EffectSettings& x = s.effects[static_cast<size_t>(e)];
		x.depth = readP(p.depth);
		for (size_t i = 0; i < kEffectSettings; ++i) {
			x.v[i] = read(p.setting[i]);
		}
		for (int k = 0; k < kRotors; ++k) {
			x.route[static_cast<size_t>(k)] = readOn(effectRoute(static_cast<Effect>(e), k));
		}
	}
	s.doppler = readP(Param::Doppler);
	s.air = readP(Param::Air);
	s.hpWet = readP(Param::HpWet);
	s.subThru = readOn(Param::SubThru);
	s.mix = readP(Param::Mix);
	s.dub = readOn(Param::Dub);
	s.seed = static_cast<int>(std::lround(readP(Param::Seed)));
	return out;
}

float valueOf(const State& state, Param param) {
	return rowOf(state)[static_cast<size_t>(param)];
}

void setValueOf(State* state, Param param, float value) {
	Row row = rowOf(*state);
	row[static_cast<size_t>(param)] = value;
	*state = stateOf(row, static_cast<size_t>(Param::kCount));
}

} // namespace feathers::fx::pinwheel
