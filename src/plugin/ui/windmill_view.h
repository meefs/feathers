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
#include "fx/windmill/windmill_types.h"
#include "plugin/ui/tooltip.h"

#include <visage/ui.h>

#include <array>
#include <cstdint>
#include <vector>

// THE WINDMILL — Windmill's hero, on its card and in its window alike: the mill seen from the front, drawn from the
// engine's readings (`windmill::Reading`). It is a readout, not a plot of a control: it takes no gesture.
//
//    ~~~  ~~    ~~~        ╲   │   ╱        THE WIND: streaks blowing in from the left, as many and as fast as the wind.
//   ~~  ~~~  ~~              ╲ │ ╱          THE SAILS: Sails lattice blades about the hub, at the engine's own turn, each
//      ~~~   ~~~        ──────●──────       darker while it covers the sound (the engine's Open); spun past the eye's
//                              ╱ │ ╲          reach, a blur disc.
//                            ╱   │   ╲        THE TOWER under the hub.
//   0 ├────────▲─────────◆────┤ Top           THE GAUGE: speed on a log scale from Top / 64 to kGaugeTop x Top, the
//     1/1 1/2 1/4 1/8 1/16 1/32               needle the speed, ◆ the Governor's target, and with Steps the ladder's
//                                             rungs, the held one lit.

namespace feathers::ui {

class WindmillView final : public visage::Frame, public TooltipSource {
public:
	WindmillView(const backplane::DeviceHost& host, DeviceInstanceId device);

	/// READ THE READINGS: true when what is drawn changed.
	bool refresh();
	void draw(visage::Canvas& canvas) override;
	[[nodiscard]] const char* tooltipAt(visage::Point local) const override;
	/// A READOUT OFFERS NO CONTROL: every control it shows is a knob, a box or a chip beside it.
	void offeredControls(std::vector<Offered>&) const override {}

	static constexpr float kGaugeHeight = 26.0f;
	static constexpr float kGaugeTop = 1.25f;   ///< the gauge's right end, in Top's
	static constexpr float kGaugeOctaves = 6.0f; ///< from Top / 64
	static constexpr int kStreaks = 18;
	/// SPUN PAST THIS MANY PASSES A SECOND, the sails are a blur disc.
	static constexpr float kBlurPassHz = 12.0f;

	struct Model {
		bool live = false;
		float turn = 0.0f;   ///< 0..1
		float speed = 0.0f;  ///< in Top's
		float target = -1.0f;
		float wind = 0.0f;
		int rung = -1;
		int sails = 4;
		float open = 1.0f;
		float topHz = 16.0f;
		float passHz = 0.0f;
		float secondsPerBeat = 0.5f;
	};
	[[nodiscard]] const Model& modelForTest() const { return model_; }

	//-- geometry, shared by the drawing and the cases -------------------------------------------------//
	[[nodiscard]] visage::Point hub() const;
	[[nodiscard]] float sailLength() const;
	[[nodiscard]] float gaugeLeft() const;
	[[nodiscard]] float gaugeRight() const;
	[[nodiscard]] float gaugeY() const;
	/// WHERE A SPEED (in Top's) SITS ON THE GAUGE: 0 and below at its left end.
	[[nodiscard]] float gaugeX(double speed) const;
	/// A SAIL's ANGLE, radians, from the engine's turn.
	[[nodiscard]] float sailAngle(int sail) const;
	/// HOW MANY STREAKS THE WIND BLOWS.
	[[nodiscard]] int streakCount() const;
	/// WHETHER THE SAILS ARE DRAWN AS A BLUR.
	[[nodiscard]] bool blurred() const;
	/// WHERE RUNG r SITS (in Top's), or -1 when the ladder is not shown or the rung is past the gauge.
	[[nodiscard]] double rungSpeed(int r) const;
	[[nodiscard]] bool laddered() const;

private:
	void drawWind(visage::Canvas& canvas) const;
	void drawMill(visage::Canvas& canvas) const;
	void drawGauge(visage::Canvas& canvas) const;
	[[nodiscard]] bool triplet() const;

	const backplane::DeviceHost& host_;
	DeviceInstanceId device_;
	Model model_ {};
	bool reducedMotion_ = false;
	std::array<float, kStreaks> streakX_ {}; ///< 0..1 across the picture
	uint64_t refreshes_ = 0;
};

} // namespace feathers::ui
