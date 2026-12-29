/*
 * Copyright © 2026 Owlet Records
 *
 * This file is part of Feathers.
 *
 * Feathers is free software: you can redistribute it and/or modify it under the terms of the GNU
 * General Public License as published by the Free Software Foundation,
 * either version 3 of the License, or (at your option) any later version.
 *
 * Feathers is distributed in the hope that it will be useful, but WITHOUT ANY WARRANTY;
 * without even the implied warranty of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License along with Feathers. If not, see
 * <https://www.gnu.org/licenses/>.
 */

#pragma once

#include "backplane/device_host.h"
#include "fx/featherverb/featherverb_types.h"
#include "plugin/ui/device_control.h"
#include "plugin/ui/featherverb_cloud_view.h"
#include "plugin/ui/featherverb_meter.h"
#include "plugin/ui/fx_card.h"
#include "plugin/ui/knob.h"
#include "plugin/ui/name_chip.h"
#include "plugin/ui/switch_chip.h"
#include "plugin/ui/value_box.h"
#include "plugin/ui/wet_highpass_control.h"

#include <array>
#include <memory>

// FEATHERVERB'S CARD — the wet cloud the window is built round, and the controls of the usual road under it.
//
//   ┌ Featherverb ────────────────── (on) ┐
//   │ [ Engine                        v ] │
//   │ ┌ wet cloud ────────────────┐ IN    │  the High pass and Low pass lines are dragged here
//   │ └───────────────────────────┘ WET GR│
//   │   Size     Room    Decay    Damping │
//   │   Input   Matrix   HP Wet   [Mix]   │  Mix's name is the Dub chip
//   │                   [Sub Thru]        │
//   └─────────────────────────────────────┘

namespace feathers::ui {

class FeatherverbCard final : public FxCard {
public:
	FeatherverbCard(backplane::DeviceHost& host, DeviceInstanceId id, Notifier* notifier = nullptr);

	void drawContent(visage::Canvas& canvas) override;
	void drawHeadExtras(visage::Canvas& canvas) override;
	bool headEnabled() const override;
	void resized() override { layOut(); }
	float laneHeightAt(float) const override { return folded() ? foldedHeight() : openHeight(); }
	float laneExtent(float cross) const override { return folded() ? kCardHeadHeight : FxCard::laneExtent(cross); }
	void setModulation(ModState* mod, EditHistory* history) override;
	void foldedChanged() override { layOut(); }
	bool updateContent() override;

	const device::Descriptor* descriptor() const override { return &fx::featherverb::kDescriptor; }
	const backplane::DeviceHost* deviceHost() const override { return &host_; }
	DeviceInstanceId device() const override { return device_; }

	static constexpr float kPad = 8.0f;
	static constexpr float kGap = 6.0f;
	static constexpr float kCloudHeight = 112.0f;
	static constexpr float kMeterWidth = 54.0f;
	static constexpr float kKnobDiameter = 32.0f;
	[[nodiscard]] static float openHeight();
	[[nodiscard]] static constexpr float foldedHeight() { return kSlotHeadHeight; }

	/// TEST SEAMS — the widgets as laid out, and the meter as drawn.
	[[nodiscard]] DeviceControl& controlForTest(size_t index) { return control(static_cast<fx::featherverb::Param>(index)); }
	[[nodiscard]] Knob* knobForTest(fx::featherverb::Param p) const;
	[[nodiscard]] ValueBox* engineForTest() const { return engine_.get(); }
	[[nodiscard]] FeatherverbCloud* cloudForTest() const { return cloud_.get(); }
	[[nodiscard]] SwitchChip* subThruForTest() const { return wet_->subThru(); }
	[[nodiscard]] SwitchChip* dubForTest() const { return dub_.get(); }
	[[nodiscard]] featherverb_meter::Fractions meterForTest() const { return featherverb_meter::read(host_, device_); }
	[[nodiscard]] visage::Bounds meterBoundsForTest() const { return meterBounds(); }

private:
	device::Modulatable* enableModulatable() override;
	[[nodiscard]] DeviceControl& control(fx::featherverb::Param p) const;
	[[nodiscard]] visage::Bounds meterBounds() const;
	void layOut();
	/// Puts `fx::featherverb::tipFor` over the controls whose text depends on the engine.
	void applyTips();
	/// Sub Thru's grey and the Mix chip's word, from the values as they stand. True if either moved.
	bool applyStates();

	backplane::DeviceHost& host_;
	DeviceInstanceId device_ = kNoInstance;
	Notifier* notifier_ = nullptr;
	mutable std::array<std::unique_ptr<DeviceControl>, static_cast<size_t>(fx::featherverb::Param::kCount)> controls_;

	std::unique_ptr<ValueBox> engine_;
	std::unique_ptr<FeatherverbCloud> cloud_;
	/// Size, Room, Decay, Damping, Input, Matrix, Mix, in the order of `kKnobs` (HP Wet is `wet_`'s).
	static constexpr std::array<fx::featherverb::Param, 7> kKnobs {
		fx::featherverb::Param::Size,      fx::featherverb::Param::Room,   fx::featherverb::Param::Decay,
		fx::featherverb::Param::Damping,   fx::featherverb::Param::InputGain, fx::featherverb::Param::Matrix,
		fx::featherverb::Param::Mix,
	};
	std::array<std::unique_ptr<Knob>, kKnobs.size()> knobs_;
	std::unique_ptr<WetHighpassControl> wet_;
	std::unique_ptr<SwitchChip> dub_; // a child of the Mix knob: declared after it, so it goes first

	featherverb_meter::Fractions drawn_ {};
	int drawnEngine_ = -1;
	int shownSubThru_ = -1;
	int shownDub_ = -1;
};

} // namespace feathers::ui
