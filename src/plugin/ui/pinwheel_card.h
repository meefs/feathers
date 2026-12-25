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
#include "plugin/ui/fader_pill.h"
#include "plugin/ui/fx_card.h"
#include "plugin/ui/knob.h"
#include "plugin/ui/pinwheel_view.h"
#include "plugin/ui/switch_chip.h"
#include "plugin/ui/trig_pad.h"
#include "plugin/ui/value_box.h"
#include "plugin/ui/widget_registry.h"

#include <array>
#include <functional>
#include <memory>
#include <vector>

// PINWHEEL'S CARD — the square flower is the hero, a column of the main controls beside it (the mock approved
// 2026-12-25 after `docs/design/device-ui.md`).
//
//   ┌──────────────┐ [ Top ]          the main rotor's fastest turn
//   │   the flower │  (◉)             the Trig, a gust on demand
//   │   (square)   │ [Hits ]          what gusts it
//   │              │ [Notes]
//   └──────────────┘
//   (◦)WIND (◦)Governor·Steps (◦)1·Depth (◦)Mix·Dub     spinner 1's Depth, its On chip the "1"
//   [Gate ▾] [Petals] [Ratio]                             spinner 1's Does, Petals, Ratio (Geared only)
//   Edge ▭▭▭▭▭▭▭▭▭▭▭▭▭▭▭                                  spinner 1's Edge
//   [1] [2] [3] [Spin] [Speed]                             the outputs' foot, each spinner's in its colour
//
// THE CARD IS NARROWER THAN IT IS TALL, so the square's side is the body's width less the column; the rows below take
// the height it leaves (spinner 1's Does sits with its Petals and Ratio, not in the column, for that reason).
//
// Spinner 1's controls are framed in its colour (`tokens::kSpin1`) and greyed while it is off. Spinners 2 and 3 are the
// window's, but their Widths are still their rings' handles here.
//
// WHAT REACHES WHAT: Top, Does, Petals and Ratio — value boxes; Hits, Notes — switch chips; Trig — the pad; Edge — an
// amount-only fader pill; Steps, Dub and spinner 1's On — the name chips of Governor, Mix and Depth; every spinner's
// Width — its ring's handle on the picture; the rest knobs; Enabled — the square in the head, drawn by `FxCard`.

namespace feathers::ui {

class PinwheelCard final : public FxCard {
public:
	PinwheelCard(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier = nullptr);
	PinwheelCard(backplane::DeviceHost&, WidgetRegistry&, size_t, Notifier* = nullptr) = delete;

	void drawContent(visage::Canvas& canvas) override;
	void drawHeadExtras(visage::Canvas& canvas) override;
	bool headEnabled() const override;
	void resized() override;
	float laneHeightAt(float cardWidth) const override;
	float laneExtent(float cross) const override;
	void setModulation(ModState* mod, EditHistory* history) override;
	void foldedChanged() override;
	bool updateContent() override;

	const device::Descriptor* descriptor() const override { return &fx::pinwheel::kDescriptor; }
	const backplane::DeviceHost* deviceHost() const override { return &host_; }
	DeviceInstanceId device() const override { return device_; }

	static constexpr float kPad = 10.0f;
	static constexpr float kRowGap = 8.0f;
	static constexpr float kStackGap = 6.0f;
	static constexpr float kKnobDiameter = 30.0f;
	static constexpr float kCellHeight = Knob::columnHeight(kKnobDiameter);
	static constexpr float kColumnWidth = 46.0f;
	static constexpr float kPillHeight = 18.0f;
	static constexpr size_t kCells = 4;

	[[nodiscard]] static float openHeight() { return kCardUnitHeight; }
	[[nodiscard]] static constexpr float foldedHeight() { return kSlotHeadHeight; }

	//-- test seams ---------------------------------------------------------------------------------//
	/// THE WIDGET A CONTROL IS ON (every spinner's Width: the picture).
	[[nodiscard]] visage::Frame* widgetForTest(fx::pinwheel::Param p) const;
	[[nodiscard]] PinwheelView* viewForTest() const { return view_.get(); }

private:
	device::Modulatable* enableModulatable() override;
	[[nodiscard]] DeviceControl& control(fx::pinwheel::Param p) const;
	void layOut();
	void refreshGreys();
	[[nodiscard]] int stateKey() const;

	backplane::DeviceHost& host_;
	DeviceInstanceId device_ = kNoInstance;
	Notifier* notifier_ = nullptr;
	int laidOutKey_ = -1;

	mutable std::vector<std::unique_ptr<DeviceControl>> controls_;
	std::unique_ptr<PinwheelView> view_;
	std::unique_ptr<ValueBox> top_;
	std::unique_ptr<TrigPad> trig_;
	std::unique_ptr<SwitchChip> hits_;
	std::unique_ptr<SwitchChip> notes_;
	std::unique_ptr<ValueBox> does_;
	std::unique_ptr<Knob> wind_;
	std::unique_ptr<Knob> governor_;
	std::unique_ptr<Knob> depth_;
	std::unique_ptr<Knob> mix_;
	std::unique_ptr<ValueBox> petals_;
	std::unique_ptr<ValueBox> ratio_;
	std::unique_ptr<FaderPill> edge_;
	// THE NAME CHIPS, the knobs' children: declared after the knobs, so they go first.
	std::unique_ptr<SwitchChip> steps_;
	std::unique_ptr<SwitchChip> on_;
	std::unique_ptr<SwitchChip> dub_;
	ModState* mod_ = nullptr;
	EditHistory* history_ = nullptr;
};

/// THE TRIG PAD's FIRE COUNT for a Pinwheel: every gust the engine counts (`pinwheel::Reading::GustSeq`).
[[nodiscard]] bool pinwheelGustFires(const backplane::DeviceHost& host, DeviceInstanceId id, uint32_t& fires);
/// WHETHER STEPS IS HEARD: only with the Governor up (the knob on the same face wakes it).
[[nodiscard]] bool pinwheelStepsHeard(const backplane::DeviceHost& host, DeviceInstanceId id);
/// WHETHER THE CLOCK BOX IS HEARD: while the Clock feed gusts, or the Governor holds the rotors to its one rate.
[[nodiscard]] bool pinwheelClockHeard(const backplane::DeviceHost& host, DeviceInstanceId id);
/// WHETHER AN EFFECT's SHARED SETTING IS HEARD: some spinner that is on uses it (the spinners' Does wake it).
[[nodiscard]] bool pinwheelEffectHeard(const backplane::DeviceHost& host, DeviceInstanceId id, fx::pinwheel::Does does);
/// WHETHER SPINNER k IS ON (its controls greyed while it is not: its On chip on the same face wakes them).
[[nodiscard]] bool pinwheelSpinnerOn(const backplane::DeviceHost& host, DeviceInstanceId id, int spinner);
/// THE THREE RINGS' WIDTH CONTROLS, for the picture's handles.
[[nodiscard]] std::array<device::Modulatable*, fx::pinwheel::kSpinners>
pinwheelWidths(const std::function<DeviceControl&(fx::pinwheel::Param)>& control);

} // namespace feathers::ui
