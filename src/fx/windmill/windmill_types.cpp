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


#include "fx/windmill/windmill_types.h"

#include <algorithm>
#include <cmath>

namespace feathers::fx::windmill {

namespace {

float coerce(const device::ParamDesc& desc, float value) {
	if (!std::isfinite(value)) {
		return static_cast<float>(desc.def);
	}
	const float clamped = device::coerceControl(desc, value);
	return desc.stepped ? static_cast<float>(std::lround(clamped)) : clamped;
}

} // namespace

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
	put(Param::Top, s.top);
	put(Param::Track, on(s.track));
	put(Param::Governor, s.governor);
	put(Param::Steps, on(s.steps));
	put(Param::Triplet, on(s.triplet));
	put(Param::Brake, on(s.brake));
	put(Param::Sails, static_cast<float>(s.sails));
	put(Param::Cut, s.cut);
	put(Param::Width, s.width);
	put(Param::Edge, s.edge);
	put(Param::Shade, static_cast<float>(s.shade));
	put(Param::Reso, s.reso);
	put(Param::Circle, s.circle);
	put(Param::Doppler, s.doppler);
	put(Param::Whoosh, s.whoosh);
	put(Param::Creak, s.creak);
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
	s.top = read(Param::Top);
	s.track = readOn(Param::Track);
	s.governor = read(Param::Governor);
	s.steps = readOn(Param::Steps);
	s.triplet = readOn(Param::Triplet);
	s.brake = readOn(Param::Brake);
	s.sails = std::clamp(readInt(Param::Sails), kSailsMin, kSailsMax);
	s.cut = read(Param::Cut);
	s.width = read(Param::Width);
	s.edge = read(Param::Edge);
	s.shade = std::clamp(readInt(Param::Shade), 0, static_cast<int>(Shade::kCount) - 1);
	s.reso = read(Param::Reso);
	s.circle = read(Param::Circle);
	s.doppler = read(Param::Doppler);
	s.whoosh = read(Param::Whoosh);
	s.creak = read(Param::Creak);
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

} // namespace feathers::fx::windmill
