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
#include "plugin/ui/fader_pill.h"
#include "plugin/ui/fx_card.h"
#include "plugin/ui/knob.h"
#include "plugin/ui/switch_chip.h"
#include "plugin/ui/trig_pad.h"
#include "plugin/ui/value_box.h"
#include "plugin/ui/widget_registry.h"
#include "plugin/ui/windmill_view.h"

#include <memory>
#include <vector>

// WINDMILL'S CARD — the mill is the hero (`CONCEPT.md`; the mock approved 2026-12-25 after `docs/design/device-ui.md`).
//
//   [Gate|Filter]           [ Top ]        what a sail does, and the fastest the sails pass
//   ┌────────────────────────────┐
//   │  ~~~   ╲ │ ╱               │         THE HERO (`WindmillView`): the mill from the front, its sails at the engine's
//   │ ~~  ────●────              │         angle, the wind, and the speed gauge (Top, the Governor's target, the
//   │      ╱ │ ╲                 │         Steps ladder). A readout: it takes no gesture.
//   │ 0 ├──▲──◆──┤ Top            │
//   └────────────────────────────┘
//   (◦)WIND (◦)CUT (◦)Governor (◦)Mix       the push, the chop's depth, the grid hold (its name chip Steps), the mix
//   (◉) [Hits] [Notes]   Edge ▭▭▭▭           (its name chip Dub); what gusts it, and the sails' edge as a pill
//
// Every other control is the window's (`WindmillExpanded`), which offers every control here and those.
//
// WHAT REACHES WHAT: Shade — a segmented control; Top — a value box; Hits and Notes — switch chips; Trig — the pad;
// Edge — an amount-only fader pill; Steps and Dub — the Governor's and Mix's name chips; the rest knobs; Enabled — the
// square in the head, drawn by `FxCard` and answered here.

namespace feathers::ui {

class WindmillCard final : public FxCard {
public:
	WindmillCard(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier = nullptr);
	WindmillCard(backplane::DeviceHost&, WidgetRegistry&, size_t, Notifier* = nullptr) = delete;

	void drawContent(visage::Canvas& canvas) override;
	void drawHeadExtras(visage::Canvas& canvas) override;
	bool headEnabled() const override;
	void resized() override;
	float laneHeightAt(float cardWidth) const override;
	float laneExtent(float cross) const override;
	void setModulation(ModState* mod, EditHistory* history) override;
	void foldedChanged() override;
	bool updateContent() override;

	const device::Descriptor* descriptor() const override { return &fx::windmill::kDescriptor; }
	const backplane::DeviceHost* deviceHost() const override { return &host_; }
	DeviceInstanceId device() const override { return device_; }

	static constexpr float kPad = 10.0f;
	static constexpr float kRowGap = 8.0f;
	static constexpr float kKnobDiameter = 30.0f;
	static constexpr float kCellHeight = Knob::columnHeight(kKnobDiameter);
	static constexpr float kSegmentHeight = 18.0f;
	static constexpr float kTopWidth = 58.0f;
	static constexpr float kPadCell = 22.0f;
	static constexpr float kFeedChipWidth = 40.0f;
	static constexpr float kPillHeight = 18.0f;
	static constexpr size_t kCells = 4;

	[[nodiscard]] static float openHeight() { return kCardUnitHeight; }
	[[nodiscard]] static constexpr float foldedHeight() { return kSlotHeadHeight; }

	//-- test seams ---------------------------------------------------------------------------------//
	[[nodiscard]] visage::Frame* widgetForTest(fx::windmill::Param p) const;
	[[nodiscard]] WindmillView* viewForTest() const { return view_.get(); }

private:
	device::Modulatable* enableModulatable() override;
	[[nodiscard]] DeviceControl& control(fx::windmill::Param p) const;
	void layOut();
	void refreshSteps();

	backplane::DeviceHost& host_;
	DeviceInstanceId device_ = kNoInstance;
	Notifier* notifier_ = nullptr;

	mutable std::vector<std::unique_ptr<DeviceControl>> controls_;
	std::unique_ptr<SegmentedControl> shade_;
	std::unique_ptr<ValueBox> top_;
	std::unique_ptr<WindmillView> view_;
	std::unique_ptr<Knob> wind_;
	std::unique_ptr<Knob> cut_;
	std::unique_ptr<Knob> governor_;
	std::unique_ptr<Knob> mix_;
	std::unique_ptr<TrigPad> trig_;
	std::unique_ptr<SwitchChip> hits_;
	std::unique_ptr<SwitchChip> notes_;
	std::unique_ptr<FaderPill> edge_;
	// THE NAME CHIPS, the knobs' children: declared after the knobs, so they go first.
	std::unique_ptr<SwitchChip> steps_;
	std::unique_ptr<SwitchChip> dub_;
	ModState* mod_ = nullptr;
	EditHistory* history_ = nullptr;
};

/// THE TRIG PAD's FIRE COUNT for a Windmill: every gust the engine counts (`windmill::Reading::GustSeq`).
[[nodiscard]] bool windmillGustFires(const backplane::DeviceHost& host, DeviceInstanceId id, uint32_t& fires);
/// WHETHER STEPS IS HEARD: only with the Governor up (the knob on the same face wakes it).
[[nodiscard]] bool windmillStepsHeard(const backplane::DeviceHost& host, DeviceInstanceId id);
/// WHETHER THE CLOCK BOX IS HEARD: while the Clock feed gusts, or the Governor holds the sails to its one rate.
[[nodiscard]] bool windmillClockHeard(const backplane::DeviceHost& host, DeviceInstanceId id);

} // namespace feathers::ui
