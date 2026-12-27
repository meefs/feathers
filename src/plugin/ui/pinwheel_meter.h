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

#include "backplane/device_host.h"
#include "plugin/ui/theme.h"

#include <visage/ui.h>

#include <algorithm>
#include <cmath>
#include <cstddef>

// A PINWHEEL METER — a thin vertical bar beside a side fader (OWLTT's level meters' place): the reading `index` over
// `full`, filled from the bottom. Wind's shows the sound's wind coming in; Drag's, the speed the main rotor reaches.

namespace feathers::ui {

class PinwheelMeter final : public visage::Frame {
public:
	PinwheelMeter(const backplane::DeviceHost& host, DeviceInstanceId device, size_t index, float full)
	    : host_(host), device_(device), index_(index), full_(full) {
		setIgnoresMouseEvents(true, false);
	}
	static constexpr float kWidth = 11.0f;

	/// READ IT: true when the bar moved.
	bool update() {
		float v = 0.0f;
		if (index_ < host_.readingCountAt(device_)) {
			const float r = host_.readingAt(device_, index_);
			v = std::isfinite(r) ? std::clamp(r / full_, 0.0f, 1.0f) : 0.0f;
		}
		if (v == level_) {
			return false;
		}
		level_ = v;
		redraw();
		return true;
	}
	[[nodiscard]] float levelForTest() const { return level_; }

	void draw(visage::Canvas& canvas) override {
		canvas.setColor(withAlpha(kLine, 0.6f));
		canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), 2.0f, 1.0f);
		const float h = level_ * std::max(0.0f, height() - 4.0f);
		canvas.setColor(kValue);
		canvas.rectangle(2.0f, height() - 2.0f - h, std::max(0.0f, width() - 4.0f), h);
	}

private:
	const backplane::DeviceHost& host_;
	DeviceInstanceId device_;
	size_t index_;
	float full_;
	float level_ = 0.0f;
};

} // namespace feathers::ui
