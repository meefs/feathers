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

#include "plugin/ui/featherverb_card.h"

#include "fx/featherverb/featherverb_tips.h"

#include <algorithm>
#include <cmath>

namespace feathers::ui {

namespace fv = fx::featherverb;

FeatherverbCard::FeatherverbCard(backplane::DeviceHost& host, DeviceInstanceId id, Notifier* notifier)
    : host_(host), device_(id), notifier_(notifier) {
	engine_ = std::make_unique<ValueBox>(control(fv::Param::SizeMode), "Engine");
	addChild(engine_.get());
	cloud_ = std::make_unique<FeatherverbCloud>(host, id, control(fv::Param::Hpf), control(fv::Param::Lpf));
	addChild(cloud_.get());
	for (size_t i = 0; i < kKnobs.size(); ++i) {
		const device::ParamDesc& d = fv::kDescriptor.params[static_cast<size_t>(kKnobs[i])];
		// MIX HAS NO CAPTION OF ITS OWN: the Dub chip stands where it would.
		knobs_[i] = std::make_unique<Knob>(control(kKnobs[i]), kKnobs[i] == fv::Param::Mix ? "" : d.shortName, notifier);
		knobs_[i]->setFaceDiameter(kKnobDiameter);
		addChild(knobs_[i].get());
	}
	wet_ = std::make_unique<WetHighpassControl>(control(fv::Param::HpWet), nullptr, control(fv::Param::SubThru), notifier,
	                                            kKnobDiameter);
	wet_->addTo(*this);
	dub_ = NameChip::attach(*knobForTest(fv::Param::Mix), control(fv::Param::Dub), "Mix");

	onMouseDown() = [this](const visage::MouseEvent& e) {
		noteCardPress(e);
		if (slotMenuAt(e.position)) {
			pressSlotMenu();
		}
		else if (const auto nowOn = enablePressAt(e.position)) {
			if (notifier_ != nullptr) {
				notifier_->say(*nowOn ? "Featherverb on" : "Featherverb off");
			}
		}
	};
}

DeviceControl& FeatherverbCard::control(fv::Param p) const {
	const auto i = static_cast<size_t>(p);
	if (controls_[i] == nullptr) {
		controls_[i] = std::make_unique<DeviceControl>(host_, device_, fv::kDescriptor, i);
	}
	return *controls_[i];
}

Knob* FeatherverbCard::knobForTest(fv::Param p) const {
	if (p == fv::Param::HpWet) {
		return wet_->hertz();
	}
	for (size_t i = 0; i < kKnobs.size(); ++i) {
		if (kKnobs[i] == p) {
			return knobs_[i].get();
		}
	}
	return nullptr;
}

device::Modulatable* FeatherverbCard::enableModulatable() { return &control(fv::Param::Enabled); }

bool FeatherverbCard::headEnabled() const { return control(fv::Param::Enabled).value() >= 0.5; }

void FeatherverbCard::setModulation(ModState* mod, EditHistory* history) {
	// THE ADAPTERS FIRST (a knob asks its control whether it may glow), then the knobs.
	for (size_t i = 0; i < controls_.size(); ++i) {
		control(static_cast<fv::Param>(i)).setModulation(mod, history);
	}
	for (auto& knob : knobs_) {
		knob->setModulation(mod, history);
	}
	wet_->setModulation(mod, history);
}

float FeatherverbCard::openHeight() {
	return kSlotHeadHeight + 4.0f + ValueBox::kHeight + kGap + kCloudHeight + kGap + 2.0f * Knob::columnHeight(kKnobDiameter)
	       + kGap + 2.0f + SwitchChip::kHeight + kGap;
}

visage::Bounds FeatherverbCard::meterBounds() const {
	if (folded()) {
		return {};
	}
	const float top = kSlotHeadHeight + 4.0f + ValueBox::kHeight + kGap;
	return { bodyLeft() + bodyWidth() - kPad - kMeterWidth, top, kMeterWidth, kCloudHeight };
}

void FeatherverbCard::layOut() {
	const bool open = !folded();
	const float left = bodyLeft() + kPad;
	const float width = std::max(0.0f, bodyWidth() - 2.0f * kPad);
	float y = kSlotHeadHeight + 4.0f;

	// `setBounds` UNCONDITIONALLY: a change of display scale moves nothing logical.
	engine_->setBounds(left, y, width, ValueBox::kHeight);
	engine_->setVisible(open);
	y += ValueBox::kHeight + kGap;

	cloud_->setBounds(left, y, std::max(0.0f, width - kMeterWidth - 2.0f), kCloudHeight);
	cloud_->setVisible(open);
	y += kCloudHeight + kGap;

	const float column = width / 4.0f;
	const float knobHeight = Knob::columnHeight(kKnobDiameter);
	const auto seat = [&](visage::Frame& frame, int at, float top) {
		frame.setBounds(left + column * static_cast<float>(at), top, column, knobHeight);
		frame.setVisible(open);
	};
	const float second = y + knobHeight + kGap;
	seat(*knobForTest(fv::Param::Size), 0, y);
	seat(*knobForTest(fv::Param::Room), 1, y);
	seat(*knobForTest(fv::Param::Decay), 2, y);
	seat(*knobForTest(fv::Param::Damping), 3, y);
	seat(*knobForTest(fv::Param::InputGain), 0, second);
	seat(*knobForTest(fv::Param::Matrix), 1, second);
	seat(*wet_->hertz(), 2, second);
	seat(*knobForTest(fv::Param::Mix), 3, second);
	NameChip::place(*knobForTest(fv::Param::Mix), *dub_);
	wet_->subThru()->setBounds(left + column * 2.0f, second + knobHeight + 2.0f, column, SwitchChip::kHeight);
	wet_->subThru()->setVisible(open);
}

void FeatherverbCard::applyTips() {
	const int size = static_cast<int>(std::lround(host_.fieldAt(device_, static_cast<size_t>(fv::Param::SizeMode))));
	if (size == drawnEngine_) {
		return;
	}
	drawnEngine_ = size;
	const int conv = static_cast<int>(std::lround(host_.fieldAt(device_, static_cast<size_t>(fv::Param::ConvMode))));
	const char* text = fv::tipFor(fv::Param::Matrix, size, conv);
	control(fv::Param::Matrix).setTooltipOverride(text != nullptr ? text : "");
}

bool FeatherverbCard::applyStates() {
	const auto at = [this](fv::Param p) { return host_.fieldAt(device_, static_cast<size_t>(p)); };
	const bool dub = at(fv::Param::Dub) >= 0.5f;
	const bool filtering = wetHighpassFiltering(at(fv::Param::HpWet), fx::kWetHighpassLog2Min, false, 0.0, 0.0);
	const bool dryDown = !dub && at(fv::Param::Mix) > 0.0f;
	wet_->refresh(filtering, dryDown);
	const int sub = filtering && dryDown ? 1 : 0;
	bool moved = sub != shownSubThru_;
	shownSubThru_ = sub;
	if (static_cast<int>(dub) != shownDub_) {
		shownDub_ = static_cast<int>(dub);
		dub_->setLabel(dub ? "Dub" : "Mix");
		moved = true;
	}
	return moved;
}

bool FeatherverbCard::updateContent() {
	bool moved = applyStates();
	applyTips(); // EVERY ROAD THAT MOVES THE ENGINE is a tick that finds it moved.
	if (folded()) {
		return moved;
	}
	moved = cloud_->refresh() || moved;
	const featherverb_meter::Fractions now = featherverb_meter::read(host_, device_);
	if (!(now == drawn_)) {
		drawn_ = now;
		moved = true;
	}
	if (moved) {
		redraw();
	}
	return moved;
}

void FeatherverbCard::drawContent(visage::Canvas& canvas) {
	if (folded()) {
		return;
	}
	featherverb_meter::draw(canvas, meterBounds(), featherverb_meter::read(host_, device_));
}

void FeatherverbCard::drawHeadExtras(visage::Canvas& canvas) { drawSlotMenu(canvas, kMuted); }

} // namespace feathers::ui
