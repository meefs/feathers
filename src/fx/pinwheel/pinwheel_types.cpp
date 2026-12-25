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

float defOf(Param p) {
	return static_cast<float>(kParamDescs[static_cast<size_t>(p)].def);
}

} // namespace

SpinnerSettings spinnerDefaults(int spinner) {
	const auto d = [&](Field f) { return defOf(spinnerParam(spinner, f)); };
	SpinnerSettings s;
	s.on = d(Field::On) >= 0.5f;
	s.rotor = static_cast<int>(std::lround(d(Field::Rotor)));
	s.ratio = static_cast<int>(std::lround(d(Field::Ratio)));
	s.massOff = d(Field::MassOff);
	s.dragOff = d(Field::DragOff);
	s.topOff = d(Field::TopOff);
	s.petals = static_cast<int>(std::lround(d(Field::Petals)));
	s.width = d(Field::Width);
	s.edge = d(Field::Edge);
	s.does = static_cast<int>(std::lround(d(Field::Does)));
	s.depth = d(Field::Depth);
	return s;
}

Row rowOf(const State& state) {
	Row row {};
	const Settings& s = state.settings;
	const auto put = [&](Param p, float v) { row[static_cast<size_t>(p)] = v; };
	const auto on = [](bool b) { return b ? 1.0f : 0.0f; };
	put(Param::Enabled, on(s.enabled));
	put(Param::FeedHits, on(s.feedHits));
	put(Param::FeedClock, on(s.feedClock));
	put(Param::FeedNotes, on(s.feedNotes));
	put(Param::Rate, static_cast<float>(s.rate));
	put(Param::Poisson, on(s.poisson));
	put(Param::Trig, s.trig);
	put(Param::Wind, s.wind);
	put(Param::Gust, s.gust);
	put(Param::Breeze, s.breeze);
	put(Param::Mass, s.mass);
	put(Param::Drag, s.drag);
	put(Param::Top, s.topRate);
	put(Param::Track, on(s.track));
	put(Param::Governor, s.governor);
	put(Param::Steps, on(s.steps));
	put(Param::Triplet, on(s.triplet));
	put(Param::Brake, on(s.brake));
	for (int k = 0; k < kSpinners; ++k) {
		const SpinnerSettings& sp = s.spinners[static_cast<size_t>(k)];
		const auto f = [&](Field field, float v) { put(spinnerParam(k, field), v); };
		f(Field::On, on(sp.on));
		f(Field::Rotor, static_cast<float>(sp.rotor));
		f(Field::Ratio, static_cast<float>(sp.ratio));
		f(Field::MassOff, sp.massOff);
		f(Field::DragOff, sp.dragOff);
		f(Field::TopOff, sp.topOff);
		f(Field::Petals, static_cast<float>(sp.petals));
		f(Field::Width, sp.width);
		f(Field::Edge, sp.edge);
		f(Field::Does, static_cast<float>(sp.does));
		f(Field::Depth, sp.depth);
	}
	put(Param::Doppler, s.doppler);
	put(Param::Air, s.air);
	put(Param::FilterCutoff, s.filterCutoff);
	put(Param::FilterReso, s.filterReso);
	put(Param::CrushBalance, s.crushBalance);
	put(Param::RepeatSlice, static_cast<float>(s.repeatSlice));
	put(Param::PanSpread, s.panSpread);
	put(Param::GateFloor, s.gateFloor);
	put(Param::HpWet, s.hpWet);
	put(Param::SubThru, on(s.subThru));
	put(Param::Mix, s.mix);
	put(Param::Dub, on(s.dub));
	put(Param::Seed, static_cast<float>(s.seed));
	return row;
}

State stateOf(const Row& row, size_t fieldsPresent) {
	State out {};
	const auto read = [&](Param p) {
		const auto i = static_cast<size_t>(p);
		const device::ParamDesc& d = kParamDescs[i];
		return i < fieldsPresent ? coerce(d, row[i]) : static_cast<float>(d.def);
	};
	const auto readInt = [&](Param p) { return static_cast<int>(std::lround(read(p))); };
	const auto readOn = [&](Param p) { return read(p) >= 0.5f; };
	Settings& s = out.settings;
	s.enabled = readOn(Param::Enabled);
	s.feedHits = readOn(Param::FeedHits);
	s.feedClock = readOn(Param::FeedClock);
	s.feedNotes = readOn(Param::FeedNotes);
	s.rate = std::clamp(readInt(Param::Rate), 0, static_cast<int>(device::kDivisionCount) - 1);
	s.poisson = readOn(Param::Poisson);
	s.trig = read(Param::Trig);
	s.wind = read(Param::Wind);
	s.gust = read(Param::Gust);
	s.breeze = read(Param::Breeze);
	s.mass = read(Param::Mass);
	s.drag = read(Param::Drag);
	s.topRate = read(Param::Top);
	s.track = readOn(Param::Track);
	s.governor = read(Param::Governor);
	s.steps = readOn(Param::Steps);
	s.triplet = readOn(Param::Triplet);
	s.brake = readOn(Param::Brake);
	for (int k = 0; k < kSpinners; ++k) {
		SpinnerSettings& sp = s.spinners[static_cast<size_t>(k)];
		const auto f = [&](Field field) { return read(spinnerParam(k, field)); };
		const auto fi = [&](Field field) { return readInt(spinnerParam(k, field)); };
		sp.on = f(Field::On) >= 0.5f;
		sp.rotor = std::clamp(fi(Field::Rotor), 0, static_cast<int>(Rotor::kCount) - 1);
		sp.ratio = std::clamp(fi(Field::Ratio), 0, static_cast<int>(kRatios.size()) - 1);
		sp.massOff = f(Field::MassOff);
		sp.dragOff = f(Field::DragOff);
		sp.topOff = f(Field::TopOff);
		sp.petals = std::clamp(fi(Field::Petals), kPetalsMin, kPetalsMax);
		sp.width = f(Field::Width);
		sp.edge = f(Field::Edge);
		sp.does = std::clamp(fi(Field::Does), 0, static_cast<int>(Does::kCount) - 1);
		sp.depth = f(Field::Depth);
	}
	s.doppler = read(Param::Doppler);
	s.air = read(Param::Air);
	s.filterCutoff = read(Param::FilterCutoff);
	s.filterReso = read(Param::FilterReso);
	s.crushBalance = read(Param::CrushBalance);
	s.repeatSlice = std::clamp(readInt(Param::RepeatSlice), 0, static_cast<int>(kSliceBeats.size()) - 1);
	s.panSpread = read(Param::PanSpread);
	s.gateFloor = read(Param::GateFloor);
	s.hpWet = read(Param::HpWet);
	s.subThru = readOn(Param::SubThru);
	s.mix = read(Param::Mix);
	s.dub = readOn(Param::Dub);
	s.seed = readInt(Param::Seed);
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
