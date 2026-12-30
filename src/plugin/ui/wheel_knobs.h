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

#include <functional>
#include <memory>
#include <utility>
#include <vector>

// THE MOUSE WHEEL TURNS KNOBS: a setting, false by default, because the wheel also scrolls the lists knobs sit in.
// While ON, the wheel over a knob that takes a hand turns it (Shift is the fine step).
//
// An editor preference and never patch state: one value for the process, a watch per editor writing it to its prefs.

namespace feathers::ui {

class WheelKnobsWatch;

namespace wheel_knobs_detail {
inline bool& slot() noexcept {
	static bool on = false;
	return on;
}
inline std::vector<WheelKnobsWatch*>& watches() {
	static std::vector<WheelKnobsWatch*> list;
	return list;
}
} // namespace wheel_knobs_detail

/// Main thread.
[[nodiscard]] inline bool wheelTurnsKnobs() noexcept {
	return wheel_knobs_detail::slot();
}

/// One editor's ear on the setting.
class WheelKnobsWatch {
public:
	explicit WheelKnobsWatch(std::function<void(bool)> changed) : changed_(std::move(changed)) {
		wheel_knobs_detail::watches().push_back(this);
	}
	~WheelKnobsWatch() { std::erase(wheel_knobs_detail::watches(), this); }
	WheelKnobsWatch(const WheelKnobsWatch&) = delete;
	WheelKnobsWatch& operator=(const WheelKnobsWatch&) = delete;

private:
	friend void setWheelTurnsKnobs(bool on);
	std::function<void(bool)> changed_;
};

inline void setWheelTurnsKnobs(bool on) {
	if (on == wheel_knobs_detail::slot()) {
		return;
	}
	wheel_knobs_detail::slot() = on;
	const std::vector<WheelKnobsWatch*> told = wheel_knobs_detail::watches();
	for (WheelKnobsWatch* w : told) {
		if (w->changed_) {
			w->changed_(on);
		}
	}
}

} // namespace feathers::ui
