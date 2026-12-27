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
#include "plugin/ui/fm_joined_cell.h"
#include "plugin/ui/fx_lane_rail.h"
#include "plugin/ui/knob.h"
#include "plugin/ui/mode_value_cell.h"
#include "plugin/ui/pill_stack.h"
#include "plugin/ui/source_arm.h"
#include "plugin/ui/pinwheel_meter.h"
#include "plugin/ui/pinwheel_view.h"
#include "plugin/ui/switch_chip.h"
#include "plugin/ui/trig_pad.h"
#include "plugin/ui/value_box.h"
#include "plugin/ui/vertical_fader.h"
#include "plugin/ui/widget_registry.h"

#include <algorithm>
#include <array>
#include <memory>
#include <vector>

// PINWHEEL'S WINDOW — round 3 (`docs/design/device-ui.md`): the effects as a column of rows left of the picture, the
// picture between its two side faders with the master Brake beside, the three rotors' groups under it, and one master
// strip.
//
//   REPEAT (R1)(R2)(R3)  (◦)Depth [Slice]      Wind ┃▮ ┌──────────┐ ▮┃ Depth  [BRAKE]   the effects in their order,
//   CRUSH  (R1)(R2)(R3)  (◦)Depth (◦)Bits/Rate      ┃▮ │  flower  │ ▮┃        (◦)Stop   each its routing chips in the
//   FILTER (R1)(R2)(R3)  (◦)Depth (◦)Cut (◦)Reso    ┃▮ │ (square) │ ▮┃                  rotors' colours; Wind left,
//   GATE   (R1)(R2)(R3)  (◦)Depth                   ┃▮ └──────────┘ ▮┃                  the overall Depth right
//   PAN    (R1)(R2)(R3)  (◦)Depth (◦)Spread
//   ┌[Rotor 1]──────────────────┐ ┌[Rotor 2] ─────────────────┐ ┌[Rotor 3] ──────────────┐ each framed in its colour,
//   │      Mass Drag [Top] [Drive] Gov·Steps │ (◦)Clutch Mass Drag [Top] [Drive] Gov·Steps │ its On the caption's chip
//   │            [Track]                     │             [Track]                         │
//   │      [Petals] Width Edge [Symmetry ▾]  │ [Ratio] [Petals] Width Edge [Symmetry ▾]    │
//   └───────────────────────────┘ └───────────────────────────┘ └────────────────────────┘
//   ──────────────────────────────────────────────────────────────────────────────────────────────
//   WIND & FEEDS                                       AROUND           [Seed ]   HP ▭▭       (◦)Mix·Dub
//   (◉)[Hits  ][Clock  ](◦)Gust (◦)Breeze (◦)Phase (◦)Doppler (◦)Air [Clock]   [Sub Thru]
//      [Notes ][Poisson]
//      [Retrig][Phase/Restart]
//
// A control whose gate is closed is hidden (the honesty rule): Poisson, and the Symmetry coordinates but the zone's.
// Greyed, because a control on this face wakes it: an effect's knobs while no rotor routed to it is on (its chips and
// the On chips); a rotor's own law at Clutch 100% or while nothing hears it, its Ratio at Clutch 0, its petals while it
// is off (its On chip); Steps with its Governor at 0; the Clock box (unless the Clock feed gusts or a Governor holds the
// one Clock rate); Sub Thru (no filter, or no wet). The window is clamped, not scrolled.

namespace feathers::ui {

class PinwheelExpanded final : public ExpandedView {
public:
	PinwheelExpanded(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier = nullptr);
	PinwheelExpanded(backplane::DeviceHost&, WidgetRegistry&, size_t, Notifier* = nullptr) = delete;
	~PinwheelExpanded() override;

	void draw(visage::Canvas& canvas) override;
	void resized() override;
	bool updateContent() override;
	visage::Point minimumSize() const override;
	visage::Point maximumSize() const override;
	std::string title() const override;
	void modulationBound(ModState* mod, EditHistory* history) override;
	void setPresentedOn(SurfaceLayers* host) override;
	/// THE POST-FX RAIL, on the right edge (SKLITTER's Post FX): collapsed to a strip by default, open a lane column.
	[[nodiscard]] FxLaneRail& laneRailForTest() const { return *lane_; }
	static constexpr const char* kLaneLabel = "POST FX";
	static constexpr const char* kLaneLine = "after the pinwheel";
	static constexpr const char* kLaneEmpty = "nothing after it yet";

	static constexpr float kPad = 14.0f;
	static constexpr float kRowGap = 10.0f;
	static constexpr float kKnobDiameter = 30.0f;
	static constexpr float kCellHeight = Knob::columnHeight(kKnobDiameter);
	static constexpr float kCell = 46.0f; ///< "CLUTCH" (39.8 px tracked) and "BREEZE" whole, less the caption's 3 px margins
	static constexpr float kGroupGap = 12.0f;
	static constexpr float kLabelHeight = 12.0f;
	static constexpr float kCaptionHeight = 18.0f; ///< a rotor group's caption line, its On chip on it
	static constexpr float kStackGap = 4.0f;
	static constexpr float kPillHeight = 18.0f;
	static constexpr float kFlower = 320.0f;
	static constexpr float kFaderWidth = 28.0f;
	static constexpr float kFaderGap = 8.0f;
	static constexpr float kBrakeWidth = 56.0f;
	/// THE MASTER STRIP's GAPS AND ITS PAIRED CELLS (HP over Sub Thru): tight, so the outputs' grid of six has room.
	static constexpr float kStripGap = 6.0f;
	static constexpr float kStripPair = 52.0f;
	/// THE EFFECTS COLUMN, compact: each row its caption over its three routing chips, its Depth a full knob, then its
	/// settings as small knobs, boxes or a segmented choice, all in one knob cell's height.
	static constexpr float kEffectLabel = 60.0f;
	static constexpr float kRouteChip = 18.0f;
	static constexpr float kEffectRowGap = 6.0f;
	static constexpr float kSmallKnob = 22.0f; ///< a secondary setting's face
	static constexpr float kSmallCell = 38.0f;
	static constexpr float kBoxCell = 56.0f; ///< a stacked cell of compact boxes: "Slice" beside "1/64" and the caret is 51 px
	/// THE ROWS, PACKED AND BALANCED (no row more than a box cell wider than another): each effect's minor settings three to
	/// a pill cell, its choices stacked as boxes and chips, a small knob only beside them — 158 .. 196 px.
	static constexpr float kPillCell = PillStack::kMinWidth;
	/// THE WIDEST ROWS, Crush's and the Gate's: Depth, a pill cell and two small cells (Repeat, the Filter and Pan a small
	/// cell less: Depth, a stack and a pill cell).
	static constexpr float kEffectsWidth = kEffectLabel + kCell + kPillCell + 2.0f * kSmallCell;
	/// A THREE-PILL CELL (`PillStack`), at a row's height.
	/// THE ROTORS' ROW: three groups of six cells; and the top row, the effects then the picture (the widest).
	static constexpr float kGroupWidth = 5.0f * kCell;
	static constexpr float kPictureWidth =
	    2.0f * (kFaderWidth + kFaderGap + PinwheelMeter::kWidth + kFaderGap) + kFlower + kFaderGap + kBrakeWidth;
	static constexpr float kContentWidth = std::max(3.0f * kGroupWidth + 2.0f * kGroupGap, kEffectsWidth + kGroupGap + kPictureWidth);
	static constexpr float kGroupHeight = kCaptionHeight + 2.0f * kCellHeight + kStackGap + 6.0f;

	//-- test seams ---------------------------------------------------------------------------------//
	[[nodiscard]] visage::Frame* widgetForTest(fx::pinwheel::Param p) const;
	[[nodiscard]] PinwheelView* viewForTest() const { return view_.get(); }
	[[nodiscard]] VerticalFader* windFaderForTest() const { return windFader_.get(); }
	[[nodiscard]] VerticalFader* depthFaderForTest() const { return depthFader_.get(); }
	[[nodiscard]] PinwheelMeter* windMeterForTest() const { return windMeter_.get(); }
	[[nodiscard]] PinwheelMeter* speedMeterForTest() const { return speedMeter_.get(); }
	/// ROTOR k's GROUP, where its frame and caption are drawn; EFFECT e's ROW.
	[[nodiscard]] visage::Bounds groupForTest(int rotor) const { return groups_[static_cast<size_t>(rotor)]; }
	[[nodiscard]] visage::Bounds effectRowForTest(fx::pinwheel::Effect e) const { return effectRows_[static_cast<size_t>(e)]; }
	/// THE COLOUR A ROUTING CHIP IS FRAMED IN: its rotor's.
	[[nodiscard]] static uint32_t routeHue(int rotor);
	/// THE CROWN's BLOCK, where its caption and frame are drawn.
	[[nodiscard]] visage::Bounds crownForTest() const { return crownBlock_; }
	/// THE OUTPUTS, in the window as on the card: one chip per output (Rotor 1, 2, 3, Crown, Spin, Speed), the very arm
	/// a host's card strip builds (`SourceArm`, dressed by `dressOutputChip`, in its colour), draggable to route. Built
	/// once the window has a modulation state to arm against (`modulationBound`); none before.
	[[nodiscard]] const std::array<std::unique_ptr<SourceArm>, static_cast<size_t>(fx::pinwheel::Out::kCount)>&
	outputArmsForTest() const {
		return outputArms_;
	}
	[[nodiscard]] visage::Bounds outputsForTest() const { return outputsBlock_; }
	/// THE WIDTH EFFECT e's ROW USES, from its Depth to its last cell (the rows are balanced to within a cell).
	[[nodiscard]] float effectRowUsedForTest(fx::pinwheel::Effect e) const;
	/// WHAT THE CROWN's EAR HEARS, as the block shows it: the pitch as a note and cents, and its confidence (the bar).
	[[nodiscard]] const std::string& crownReadoutForTest() const { return crownReadout_; }
	[[nodiscard]] float crownConfidenceForTest() const { return crownConfidence_; }

protected:
	void onInnerNestChanged() override;

private:
	/// THE RAIL OVER THE LANE, OR A PHANTOM WHILE THERE IS NONE — re-asked every tick (a contemporaneous handle).
	bool followLane(void* held);
	[[nodiscard]] float railWidth() const;
	/// ONE ROTOR's WIDGETS.
	struct Group {
		std::unique_ptr<SwitchChip> on; ///< on the caption line
		std::unique_ptr<Knob> clutch;   ///< rotors 2 and 3
		std::unique_ptr<ValueBox> ratio;
		std::unique_ptr<Knob> mass;
		std::unique_ptr<Knob> drag;
		std::unique_ptr<ValueBox> top;
		std::unique_ptr<ValueBox> track; ///< Off | Note | Pitch
		std::unique_ptr<SwitchChip> drive;
		std::unique_ptr<FaderPill> spread; ///< on the caption line, between On and Drive: the petals across the ears
		std::unique_ptr<Knob> governor;
		std::unique_ptr<ValueBox> petals;
		std::unique_ptr<Knob> width;
		std::unique_ptr<Knob> edge;
		std::unique_ptr<ModeValueCell> sym;
		std::unique_ptr<SwitchChip> steps; ///< the Governor's name chip: last, so it goes first
	};
	/// ONE EFFECT's WIDGETS: its routing chips, its Depth, and one widget per setting (`kEffectParams`' order) — a small
	/// knob, a box for a stepped choice, or a segmented control where its choices fit (Filter's Type).
	struct EffectRow {
		std::array<std::unique_ptr<SwitchChip>, fx::pinwheel::kRotors> route;
		std::unique_ptr<Knob> depth;
		std::array<std::unique_ptr<visage::Frame>, fx::pinwheel::kEffectSettings> setting;
		std::unique_ptr<PillStack> pills; ///< the house three-pill cell (the Filter's Cutoff, Reso, Drive), if it has one
	};
	void setSettingActive(visage::Frame* w, bool heard);

	[[nodiscard]] DeviceControl& control(fx::pinwheel::Param p) const;
	[[nodiscard]] bool isLive(fx::pinwheel::Param p) const;
	void layOut();
	void refreshGreys();
	[[nodiscard]] int stateKey() const;

	backplane::DeviceHost& host_;
	DeviceInstanceId device_ = kNoInstance;
	Notifier* notifier_ = nullptr;
	int laidOutKey_ = -1;
	std::array<visage::Bounds, fx::pinwheel::kRotors> groups_ {};
	std::array<visage::Bounds, fx::pinwheel::kEffects> effectRows_ {};
	std::array<float, fx::pinwheel::kEffects> effectUsed_ {};
	float stripY_ = 0.0f;
	float aroundX_ = 0.0f;

	mutable std::vector<std::unique_ptr<DeviceControl>> controls_;
	/// HELD BEFORE THE RAIL IS BUILT OVER IT, AND DECLARED BEFORE IT so it outlives its teardown (COMP's).
	backplane::DeviceHost::SurfacePin chainPin_;
	std::unique_ptr<FxLaneRail> lane_;
	bool phantomShown_ = false;
	bool pendingAddMenu_ = false;
	std::unique_ptr<PinwheelView> view_;
	std::unique_ptr<VerticalFader> windFader_;
	std::unique_ptr<VerticalFader> depthFader_;
	std::unique_ptr<PinwheelMeter> windMeter_;
	std::unique_ptr<PinwheelMeter> speedMeter_;
	std::unique_ptr<SwitchChip> brake_;
	std::unique_ptr<Knob> brakeTime_; ///< under the Brake: how hard it stops
	// THE CROWN, under the Brake in the same column, in violet: its On, Ratio and Depth.
	std::unique_ptr<SwitchChip> crownOn_;
	/// THE CROWN's RATIO, "n : d" in one cell as FM Source's ratio is (`FmJoinedCell`, two compact integer boxes).
	std::unique_ptr<ValueBox> crownNum_;
	std::unique_ptr<ValueBox> crownDen_;
	std::unique_ptr<FmJoinedCell> crownRatio_;
	std::unique_ptr<Knob> crownDepth_;
	std::unique_ptr<FaderPill> crownGlide_; ///< how the heard pitch slides, "off" at the bottom (LogSeconds)
	visage::Bounds crownBlock_ {};
	std::string crownReadout_ = "\u2014";
	float crownConfidence_ = 0.0f;
	float crownReadoutY_ = 0.0f;
	std::unique_ptr<TrigPad> trig_;
	std::unique_ptr<SwitchChip> hits_;
	std::unique_ptr<SwitchChip> notes_;
	std::unique_ptr<SwitchChip> clock_;
	std::unique_ptr<SwitchChip> poisson_;
	std::unique_ptr<Knob> gust_;
	std::unique_ptr<Knob> breeze_;
	std::unique_ptr<SwitchChip> retrig_; ///< a note snaps the pattern back to Phase
	std::unique_ptr<SwitchChip> retrigMode_; ///< Phase / Restart, beside Retrig: greyed while Retrig is off
	std::unique_ptr<Knob> phase_;
	std::unique_ptr<PillStack> around_; ///< AROUND: Doppler and Air, the two-pill form
	std::unique_ptr<ValueBox> seed_;
	std::unique_ptr<ValueBox> rate_;
	std::unique_ptr<FaderPill> hpWet_;
	std::unique_ptr<SwitchChip> subThru_;
	std::unique_ptr<Knob> mix_;
	std::array<EffectRow, fx::pinwheel::kEffects> effects_ {};
	std::array<Group, fx::pinwheel::kRotors> rotors_ {};
	// THE NAME CHIP, Mix's child: declared after every knob, so it goes first.
	std::unique_ptr<SwitchChip> dub_;
	// THE OUTPUTS' CHIPS, in the master strip between HP and Mix.
	std::array<std::unique_ptr<SourceArm>, static_cast<size_t>(fx::pinwheel::Out::kCount)> outputArms_ {};
	visage::Bounds outputsBlock_ {};
	void layOutOutputArms();
};

} // namespace feathers::ui
