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
#include "plugin/ui/controls.h"
#include "plugin/ui/device_control.h"
#include "plugin/ui/expanded_overlay.h"
#include "plugin/ui/fader_pill.h"
#include "plugin/ui/knob.h"
#include "plugin/ui/switch_chip.h"
#include "plugin/ui/trig_pad.h"
#include "plugin/ui/value_box.h"
#include "plugin/ui/widget_registry.h"
#include "plugin/ui/windmill_view.h"

#include <array>
#include <memory>
#include <vector>

// WINDMILL'S WINDOW — its own layout, not the card stretched (`docs/design/device-ui.md`, Wax's window the reference): the
// mill large, then the controls in labelled groups, and the master strip along the bottom with Mix last.
//
//   ┌──────────────────────────────────────────────────────────────────────────┐
//   │  the mill, large — its sails, the wind, the gauge (Top, target, ladder)   │
//   └──────────────────────────────────────────────────────────────────────────┘
//   WIND                                             AROUND YOU        THE MILL'S SOUND
//   (◉) [Hits ] [Clock  ] (◯)Wind (◯)Gust (◯)Breeze  (◯)Circle (◯)Doppler (◯)Whoosh (◯)Creak    Poisson: Clock on
//       [Notes] [Poisson]
//   THE MILL                                          SAILS
//   [Mass] (◯)Drag [Top  ] (◯)Governor·Steps [Triplet] [Sails] (◯)Cut (◯)Width (◯)Edge [Gate|Filter]  Triplet: Steps;
//                  [Track]                   [Brake  ]                                Reso ▭▭▭▭       Reso: Filter
//   ──────────────────────────────────────────────────────────────────────────
//   [Seed]                                            HP ▭▭▭ [Sub Thru]   (◯)Mix·Dub
//   [Clock]
//
// A control whose gate is closed is hidden (the honesty rule). Greyed, because a control on the same face wakes it: the
// Clock box (unless the Clock feed gusts or the Governor holds the one Clock rate), Steps (the Governor at 0) and Sub
// Thru (no filter, or no wet). The window is clamped, not scrolled.

namespace feathers::ui {

class WindmillExpanded final : public ExpandedView {
public:
	WindmillExpanded(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier = nullptr);
	WindmillExpanded(backplane::DeviceHost&, WidgetRegistry&, size_t, Notifier* = nullptr) = delete;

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
	static constexpr float kShadeWidth = 84.0f; ///< Gate|Filter and the Reso pill: wider than a cell, so both names fit
	static constexpr float kPictureHeight = 260.0f;
	/// THE WIDEST ROW, the first: ten cells in three groups.
	static constexpr float kContentWidth = 10.0f * kCell + 2.0f * kGroupGap;

	//-- test seams ---------------------------------------------------------------------------------//
	[[nodiscard]] visage::Frame* widgetForTest(fx::windmill::Param p) const;
	[[nodiscard]] WindmillView* viewForTest() const { return view_.get(); }

private:
	[[nodiscard]] DeviceControl& control(fx::windmill::Param p) const;
	[[nodiscard]] bool isLive(fx::windmill::Param p) const;
	void layOut();
	void refreshGreys();
	[[nodiscard]] int stateKey() const;

	backplane::DeviceHost& host_;
	DeviceInstanceId device_ = kNoInstance;
	Notifier* notifier_ = nullptr;
	int laidOutKey_ = -1;
	float row1Y_ = 0.0f;
	float row2Y_ = 0.0f;
	float aroundX_ = 0.0f;
	float soundX_ = 0.0f;
	float sailsX_ = 0.0f;
	float stripY_ = 0.0f;

	mutable std::vector<std::unique_ptr<DeviceControl>> controls_;
	std::unique_ptr<WindmillView> view_;
	std::unique_ptr<TrigPad> trig_;
	std::unique_ptr<SwitchChip> hits_;
	std::unique_ptr<SwitchChip> notes_;
	std::unique_ptr<SwitchChip> clock_;
	std::unique_ptr<SwitchChip> poisson_;
	std::unique_ptr<Knob> wind_;
	std::unique_ptr<Knob> gust_;
	std::unique_ptr<Knob> breeze_;
	std::unique_ptr<Knob> circle_;
	std::unique_ptr<Knob> doppler_;
	std::unique_ptr<Knob> whoosh_;
	std::unique_ptr<Knob> creak_;
	std::unique_ptr<ValueBox> mass_;
	std::unique_ptr<Knob> drag_;
	std::unique_ptr<ValueBox> top_;
	std::unique_ptr<SwitchChip> track_;
	std::unique_ptr<Knob> governor_;
	std::unique_ptr<SwitchChip> triplet_;
	std::unique_ptr<SwitchChip> brake_;
	std::unique_ptr<ValueBox> sails_;
	std::unique_ptr<Knob> cut_;
	std::unique_ptr<Knob> width_;
	std::unique_ptr<Knob> edge_;
	std::unique_ptr<SegmentedControl> shade_;
	std::unique_ptr<FaderPill> reso_;
	std::unique_ptr<ValueBox> seed_;
	std::unique_ptr<ValueBox> rate_;
	std::unique_ptr<FaderPill> hpWet_; ///< HP and Sub Thru, one cell
	std::unique_ptr<SwitchChip> subThru_;
	std::unique_ptr<Knob> mix_;
	// THE NAME CHIPS, the knobs' children: declared after every knob, so they go first.
	std::unique_ptr<SwitchChip> steps_;
	std::unique_ptr<SwitchChip> dub_;
};

} // namespace feathers::ui
