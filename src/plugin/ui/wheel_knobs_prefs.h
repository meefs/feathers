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

#include "plugin/editor_prefs.h"
#include "plugin/ui/wheel_knobs.h"

#include <memory>

// THE WHEEL SETTING, KEPT IN AN EDITOR'S PREFS (`wheel_knobs.h`).

namespace feathers::ui {

/// The key: `on` or `off`. No line reads OFF, the default.
inline constexpr const char* kWheelKnobsPrefKey = "knob.wheel_turns";

/// At an editor's startup: the stored choice becomes the process's.
inline void restoreWheelTurnsKnobs(const EditorPrefs& prefs) {
	setWheelTurnsKnobs(prefs.text(kWheelKnobsPrefKey) == "on");
}

/// For an editor's lifetime: every change in the process is written to `prefs`.
[[nodiscard]] inline std::unique_ptr<WheelKnobsWatch> keepWheelTurnsKnobsIn(EditorPrefs& prefs) {
	return std::make_unique<WheelKnobsWatch>([&prefs](bool on) { prefs.setText(kWheelKnobsPrefKey, on ? "on" : "off"); });
}

} // namespace feathers::ui
