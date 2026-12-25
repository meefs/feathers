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
#include "fx/pinwheel/pinwheel_types.h"
#include "plugin/ui/controls.h"
#include "plugin/ui/device_control.h"
#include "plugin/ui/expanded_overlay.h"
#include "plugin/ui/fader_pill.h"
#include "plugin/ui/knob.h"
#include "plugin/ui/pinwheel_meter.h"
#include "plugin/ui/pinwheel_view.h"
#include "plugin/ui/switch_chip.h"
#include "plugin/ui/trig_pad.h"
#include "plugin/ui/value_box.h"
#include "plugin/ui/vertical_fader.h"
#include "plugin/ui/widget_registry.h"

#include <array>
#include <memory>
#include <vector>

// PINWHEEL'S WINDOW — OWLTT's own layout (`owltt_expanded.h`): the picture in the middle with a fader either side, the
// per-spinner groups under it, the rest in captioned rows in the house form, and the master strip.
//
//   Wind ┃ ▮  ┌──────────────┐  ▮ ┃ Drag       WIND left of the flower (what pushes in, OWLTT's Drive) and DRAG right
//        ┃ ▮  │  the flower  │  ▮ ┃            of it (what holds back), the same fader at the same size, mirrored; the
//        ┃ ▮  │   (square)   │  ▮ ┃            meters between: the wind coming in, the speed the main rotor reaches.
//             └──────────────┘
//   ┌ SPINNER 1 (red) ──────┐ ┌ SPINNER 2 (orange) ───┐ ┌ SPINNER 3 (green) ────┐   each framed and captioned in its colour
//   │ (◯)1·Depth [Does▾] (◯)Width (◯)Edge │ …         │ …                     │
//   │ [Petals] [Geared|Free]                │           │                       │
//   │          [Ratio]  or  Mass▭ Drag▭ Top▭│           │                       │   Ratio: Geared; its own rotor's: Free
//   └───────────────────────┘ └───────────────────────┘ └───────────────────────┘
//   WIND & FEEDS                          AROUND
//   (◉)[Hits ][Clock  ](◯)Gust(◯)Breeze   (◯)Doppler (◯)Air
//      [Notes][Poisson]
//   SPIN
//   [Mass] [Top  ] (◯)Governor·Steps [Triplet] [Brake]                               Top on the grid, then Hz
//          [Track]
//   EFFECTS  FILTER            CRUSH          REPEAT    PAN       GATE               each greyed while no spinner that is on
//            (◯)Cutoff (◯)Reso (◯)Bits/Rate   [Slice]   (◯)Spread (◯)Floor           uses its effect
//   ────────────────────────────────────────────────────────────────────────────
//   [Seed]                                                       HP ▭▭ [Sub Thru]   (◯)Mix·Dub
//   [Clock]
//
// A control whose gate is closed is hidden (the honesty rule). Greyed, because a control on the same face wakes it: the
// Clock box (unless the Clock feed gusts or the Governor holds the one Clock rate), Steps (the Governor at 0), Sub Thru
// (no filter, or no wet), every control of a spinner that is off (its On chip), and each EFFECTS setting no spinner that
// is on uses (the spinners' Does). The window is clamped, not scrolled.

namespace feathers::ui {

class PinwheelExpanded final : public ExpandedView {
public:
	PinwheelExpanded(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier = nullptr);
	PinwheelExpanded(backplane::DeviceHost&, WidgetRegistry&, size_t, Notifier* = nullptr) = delete;

	void draw(visage::Canvas& canvas) override;
	void resized() override;
	bool updateContent() override;
	visage::Point minimumSize() const override;
	visage::Point maximumSize() const override;
	std::string title() const override;
	void modulationBound(ModState* mod, EditHistory* history) override;

	static constexpr float kPad = 14.0f;
	static constexpr float kRowGap = 10.0f;
	static constexpr float kKnobDiameter = Knob::kEngineRailDiameter;
	static constexpr float kCellHeight = Knob::columnHeight(kKnobDiameter);
	static constexpr float kCell = 60.0f;
	static constexpr float kGroupGap = 24.0f;
	static constexpr float kLabelHeight = 12.0f;
	static constexpr float kStackGap = 6.0f;
	static constexpr float kPillHeight = 18.0f;
	static constexpr float kSegmentHeight = 18.0f;
	static constexpr float kFlower = 300.0f;
	static constexpr float kFaderWidth = 28.0f;
	static constexpr float kFaderGap = 8.0f;
	/// THE SPINNERS' ROW, the widest: three groups of four cells.
	static constexpr float kGroupWidth = 4.0f * kCell;
	static constexpr float kContentWidth = 3.0f * kGroupWidth + 2.0f * kGroupGap;

	//-- test seams ---------------------------------------------------------------------------------//
	[[nodiscard]] visage::Frame* widgetForTest(fx::pinwheel::Param p) const;
	[[nodiscard]] PinwheelView* viewForTest() const { return view_.get(); }
	[[nodiscard]] VerticalFader* windFaderForTest() const { return windFader_.get(); }
	[[nodiscard]] VerticalFader* dragFaderForTest() const { return dragFader_.get(); }
	[[nodiscard]] PinwheelMeter* windMeterForTest() const { return windMeter_.get(); }
	[[nodiscard]] PinwheelMeter* speedMeterForTest() const { return speedMeter_.get(); }
	/// SPINNER k's GROUP, where its frame and caption are drawn.
	[[nodiscard]] visage::Bounds groupForTest(int spinner) const { return groups_[static_cast<size_t>(spinner)]; }

private:
	/// ONE SPINNER's WIDGETS.
	struct Group {
		std::unique_ptr<Knob> depth;
		std::unique_ptr<ValueBox> does;
		std::unique_ptr<Knob> width;
		std::unique_ptr<Knob> edge;
		std::unique_ptr<ValueBox> petals;
		std::unique_ptr<SegmentedControl> rotor;
		std::unique_ptr<ValueBox> ratio;
		std::array<std::unique_ptr<FaderPill>, 3> offsets; ///< Mass, Drag, Top
		std::unique_ptr<SwitchChip> on; ///< the Depth knob's name chip: last, so it goes first
	};

	[[nodiscard]] DeviceControl& control(fx::pinwheel::Param p) const;
	[[nodiscard]] bool isLive(fx::pinwheel::Param p) const;
	void layOut();
	void refreshGreys();
	[[nodiscard]] int stateKey() const;

	backplane::DeviceHost& host_;
	DeviceInstanceId device_ = kNoInstance;
	Notifier* notifier_ = nullptr;
	int laidOutKey_ = -1;
	std::array<visage::Bounds, fx::pinwheel::kSpinners> groups_ {};
	float rowY_ = 0.0f;
	float spinY_ = 0.0f;
	float effectsY_ = 0.0f;
	float aroundX_ = 0.0f;
	std::array<float, 5> effectX_ {}; ///< each EFFECTS group's x: Filter, Crush, Repeat, Pan, Gate
	float stripY_ = 0.0f;

	mutable std::vector<std::unique_ptr<DeviceControl>> controls_;
	std::unique_ptr<PinwheelView> view_;
	std::unique_ptr<VerticalFader> windFader_;
	std::unique_ptr<VerticalFader> dragFader_;
	std::unique_ptr<PinwheelMeter> windMeter_;
	std::unique_ptr<PinwheelMeter> speedMeter_;
	std::unique_ptr<TrigPad> trig_;
	std::unique_ptr<SwitchChip> hits_;
	std::unique_ptr<SwitchChip> notes_;
	std::unique_ptr<SwitchChip> clock_;
	std::unique_ptr<SwitchChip> poisson_;
	std::unique_ptr<Knob> gust_;
	std::unique_ptr<Knob> breeze_;
	std::unique_ptr<ValueBox> mass_;
	std::unique_ptr<ValueBox> top_;
	std::unique_ptr<SwitchChip> track_;
	std::unique_ptr<Knob> governor_;
	std::unique_ptr<SwitchChip> triplet_;
	std::unique_ptr<SwitchChip> brake_;
	std::unique_ptr<Knob> doppler_;
	std::unique_ptr<Knob> air_;
	// THE EFFECTS ROW: each effect's shared setting, every spinner using it.
	std::unique_ptr<Knob> cutoff_;
	std::unique_ptr<Knob> reso_;
	std::unique_ptr<Knob> balance_;
	std::unique_ptr<ValueBox> slice_;
	std::unique_ptr<Knob> spread_;
	std::unique_ptr<Knob> floor_;
	std::unique_ptr<ValueBox> seed_;
	std::unique_ptr<ValueBox> rate_;
	std::unique_ptr<FaderPill> hpWet_;
	std::unique_ptr<SwitchChip> subThru_;
	std::unique_ptr<Knob> mix_;
	std::array<Group, fx::pinwheel::kSpinners> spinners_ {};
	// THE NAME CHIPS, the knobs' children: declared after every knob, so they go first.
	std::unique_ptr<SwitchChip> steps_;
	std::unique_ptr<SwitchChip> dub_;
};

} // namespace feathers::ui
