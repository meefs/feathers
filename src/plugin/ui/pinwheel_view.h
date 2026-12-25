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
#include "device/modulatable.h"
#include "fx/pinwheel/pinwheel_types.h"
#include "plugin/ui/frame_watchers.h"
#include "plugin/ui/mod_handle.h"
#include "plugin/ui/mod_state.h"
#include "plugin/ui/tooltip.h"

#include <visage/ui.h>

#include <array>
#include <cstdint>
#include <vector>

// THE PINWHEEL — Pinwheel's hero, on its card and in its window alike: an abstract line-art flower, face on, centred, no
// stem, drawn from the engine's readings (`pinwheel::Reading`). It is square: it draws in the largest square its frame
// holds, centred.
//
//          ╭───╮                 THE RINGS: one per spinner, spinner 1 innermost, each in its own colour (`kSpin1..3`),
//       ╭─(  ◆  )─╮              its petals' outlines at its own rotor's turn and at its Width, each brighter while it
//      (  ╭─────╮  )             acts; a ring that is off a faint dotted circle; a Free ring a small tick on its rim for
//      ( (  ╰▲╯  ) )             its own speed (on the gauge's scale).
//       ╰─(     )─╯              THE GAUGE, in the centre: the main rotor's speed as an arc (Top / 64 .. 1.25 Top, log),
//          ╰───╯                 the needle its speed, Top a tick, the Governor's target a diamond, and with Steps the
//                                ladder's rungs as ticks, the held one lit.
//
// Each ring is its Width's handle: a one-axis `ModHandle` at the ring's top, dragged radially (outward is wider), armed
// it routes a source, right-clicked on a route it opens the sources menu — Bubbles' Size handle's pattern.

namespace feathers::ui {

class PinwheelView final : public visage::Frame, public TooltipSource {
public:
	PinwheelView(const backplane::DeviceHost& host, DeviceInstanceId device,
	             std::array<device::Modulatable*, fx::pinwheel::kSpinners> widths);

	/// READ THE READINGS: true when what is drawn changed.
	bool refresh();
	void refreshWatch();
	void draw(visage::Canvas& canvas) override;
	[[nodiscard]] const char* tooltipAt(visage::Point local) const override;
	void offeredControls(std::vector<Offered>& out) const override;
	[[nodiscard]] ModHandlePlan modPlanOf(int ring) const { return mods_[static_cast<size_t>(ring)].plan(); }

	static constexpr float kHandleRadius = 4.5f;
	static constexpr float kGaugeTop = 1.25f;    ///< the gauge's far end, in Top's
	static constexpr float kGaugeOctaves = 6.0f; ///< from Top / 64
	static constexpr float kGaugeStart = 2.35619449f; ///< 135 degrees: the arc runs clockwise from here
	static constexpr float kGaugeSweep = 4.71238898f; ///< 270 degrees

	struct Ring {
		bool on = false;
		bool free = false;
		float angle = 0.0f; ///< 0..1 of a turn
		float shape = 0.0f; ///< its petal window now
		float speed = 0.0f; ///< its rotor's, in its Top's
		int petals = 1;
		double width = 0.5; ///< the share of a pass a petal covers (`petalWidthOf`)
		float edge = 0.2f;  ///< its outline, round to lotus (`petalOutlineOf`)
		double mass = 0.5;  ///< its rotor's Mass, seconds: the spin's, or a Free ring's own
	};
	struct Model {
		bool live = false;
		float speed = 0.0f;
		float target = -1.0f;
		int rung = -1;
		float topHz = 8.0f;
		float secondsPerBeat = 0.5f;
		std::array<Ring, fx::pinwheel::kSpinners> rings {};
	};
	[[nodiscard]] const Model& modelForTest() const { return model_; }

	//-- geometry, in the view's own coordinates, shared by the drawing, the hit tests and the cases ------------//
	[[nodiscard]] visage::Point centre() const;
	[[nodiscard]] float radius() const;         ///< the flower's outer edge
	[[nodiscard]] float gaugeRadius() const;    ///< the centre gauge's arc
	[[nodiscard]] float ringInner(int ring) const;
	[[nodiscard]] float ringOuter(int ring) const;
	/// WHERE A WIDTH (0..1, the control's value) PUTS ITS RING's HANDLE, radially, and back.
	[[nodiscard]] float handleRadius(int ring, double width) const;
	[[nodiscard]] double widthAtRadius(int ring, float r) const;
	[[nodiscard]] visage::Point handleCentre(int ring) const;
	[[nodiscard]] int handleAt(visage::Point p) const;
	/// A SPEED (in Top's) ON THE GAUGE's SCALE, 0..1 of its sweep; 0 for the left end and below.
	[[nodiscard]] static double gaugeU(double speed);
	[[nodiscard]] static float gaugeAngle(double speed);
	/// PETAL j OF RING k's CENTRE ANGLE, radians (0 at the right, clockwise on screen), from its rotor's turn.
	[[nodiscard]] float petalAngle(int ring, int petal) const;
	/// HOW BRIGHT RING k's PETALS ARE DRAWN, 0..1: dim at rest, full while acting.
	[[nodiscard]] float ringBrightness(int ring) const;
	/// HOW SOLIDLY RING k's PETALS ARE FILLED, 0..kMaxFill: by its rotor's Mass, log across Mass's range.
	[[nodiscard]] float ringFill(int ring) const;
	static constexpr float kMaxFill = 0.6f;
	/// RING k's PETAL OUTLINE at x across a petal (-1 .. 1, 0 its centre line): the radius it is drawn at — the inner
	/// edge plus `petalOutlineOf(1 - |x|)` of the band, the very curve that cuts the sound.
	[[nodiscard]] float outlineRadius(int ring, float x) const;
	static constexpr int kOutlineSteps = 16;
	[[nodiscard]] double rungSpeed(int r) const;
	[[nodiscard]] bool laddered() const { return model_.live && model_.rung >= 0; }
	[[nodiscard]] static uint32_t ringColour(int ring);

private:
	[[nodiscard]] float fieldOf(fx::pinwheel::Param p) const;
	void drawRing(visage::Canvas& canvas, int ring) const;
	void drawGauge(visage::Canvas& canvas) const;

	const backplane::DeviceHost& host_;
	DeviceInstanceId device_;
	std::array<device::Modulatable*, fx::pinwheel::kSpinners> widths_ {};
	std::array<ModHandle, fx::pinwheel::kSpinners> mods_ {};
	Model model_ {};
	bool reducedMotion_ = false;
	int dragging_ = -1;
	bool gestureOpen_ = false;
	int hovering_ = -1;
	ModState* watched_ = nullptr;
	Watch watch_ {};
};

} // namespace feathers::ui
