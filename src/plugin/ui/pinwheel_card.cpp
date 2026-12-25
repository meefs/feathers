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


#include "plugin/ui/pinwheel_card.h"

#include "plugin/ui/name_chip.h"
#include "plugin/ui/theme.h"

#include <algorithm>
#include <cmath>
#include <functional>

namespace feathers::ui {

namespace pw = fx::pinwheel;

bool pinwheelGustFires(const backplane::DeviceHost& host, DeviceInstanceId id, uint32_t& fires) {
	if (host.readingCountAt(id) < static_cast<size_t>(pw::Reading::kCount)) {
		return false;
	}
	const float v = host.readingAt(id, static_cast<size_t>(pw::Reading::GustSeq));
	fires = std::isfinite(v) && v >= 0.0f ? static_cast<uint32_t>(std::lround(v)) : 0u;
	return true;
}

bool pinwheelStepsHeard(const backplane::DeviceHost& host, DeviceInstanceId id) {
	return host.fieldAt(id, static_cast<size_t>(pw::Param::Governor)) > 0.0f;
}

bool pinwheelClockHeard(const backplane::DeviceHost& host, DeviceInstanceId id) {
	const bool feed = host.fieldAt(id, static_cast<size_t>(pw::Param::FeedClock)) >= 0.5f;
	const bool governed = host.fieldAt(id, static_cast<size_t>(pw::Param::Governor)) > 0.0f
	                      && host.fieldAt(id, static_cast<size_t>(pw::Param::Steps)) < 0.5f;
	return feed || governed;
}

bool pinwheelSpinnerOn(const backplane::DeviceHost& host, DeviceInstanceId id, int spinner) {
	return host.fieldAt(id, static_cast<size_t>(pw::spinnerParam(spinner, pw::Field::On))) >= 0.5f;
}

bool pinwheelEffectHeard(const backplane::DeviceHost& host, DeviceInstanceId id, pw::Does does) {
	for (int k = 0; k < pw::kSpinners; ++k) {
		if (pinwheelSpinnerOn(host, id, k)
		    && std::lround(host.fieldAt(id, static_cast<size_t>(pw::spinnerParam(k, pw::Field::Does)))) == static_cast<long>(does)) {
			return true;
		}
	}
	return false;
}

std::array<device::Modulatable*, pw::kSpinners> pinwheelWidths(const std::function<DeviceControl&(pw::Param)>& control) {
	std::array<device::Modulatable*, pw::kSpinners> out {};
	for (int k = 0; k < pw::kSpinners; ++k) {
		out[static_cast<size_t>(k)] = &control(pw::spinnerParam(k, pw::Field::Width));
	}
	return out;
}

PinwheelCard::PinwheelCard(backplane::DeviceHost& host, WidgetRegistry&, DeviceInstanceId id, Notifier* notifier)
    : host_(host), device_(id), notifier_(notifier) {
	controls_.resize(static_cast<size_t>(pw::Param::kCount));
	view_ = std::make_unique<PinwheelView>(host_, device_, pinwheelWidths([this](pw::Param p) -> DeviceControl& { return control(p); }));
	top_ = std::make_unique<ValueBox>(control(pw::Param::Top), "Top");
	{
		// TOP READS ON THE GRID (1/1 .. 1/32), THEN IN HZ: the device's own text.
		const DeviceControl* adapter = &control(pw::Param::Top);
		top_->setReadoutFormatter([adapter](double at) { return adapter->textAt(at); });
	}
	trig_ = std::make_unique<TrigPad>(control(pw::Param::Trig),
	                                  [&host, id](uint32_t& fires) { return pinwheelGustFires(host, id, fires); });
	hits_ = std::make_unique<SwitchChip>(control(pw::Param::FeedHits), "Hits");
	notes_ = std::make_unique<SwitchChip>(control(pw::Param::FeedNotes), "Notes");
	does_ = std::make_unique<ValueBox>(control(pw::spinnerParam(0, pw::Field::Does)), "Does");
	const auto knob = [&](pw::Param p, const char* caption) {
		auto k = std::make_unique<Knob>(control(p), caption, notifier_);
		k->setFaceDiameter(kKnobDiameter);
		return k;
	};
	wind_ = knob(pw::Param::Wind, "Wind");
	governor_ = knob(pw::Param::Governor, "");
	depth_ = knob(pw::spinnerParam(0, pw::Field::Depth), "");
	mix_ = knob(pw::Param::Mix, "");
	petals_ = std::make_unique<ValueBox>(control(pw::spinnerParam(0, pw::Field::Petals)), "Petals");
	ratio_ = std::make_unique<ValueBox>(control(pw::spinnerParam(0, pw::Field::Ratio)), "Ratio");
	edge_ = std::make_unique<FaderPill>(control(pw::spinnerParam(0, pw::Field::Edge)), "Edge");
	// THE NAMES THAT ARE SWITCHES (`NameChip`): Governor or Steps, spinner 1 on, Mix or Dub.
	steps_ = NameChip::attach(*governor_, control(pw::Param::Steps), "Governor");
	on_ = NameChip::attach(*depth_, control(pw::spinnerParam(0, pw::Field::On)), "1");
	dub_ = NameChip::attach(*mix_, control(pw::Param::Dub), "Mix");
	for (visage::Frame* f : std::initializer_list<visage::Frame*> { view_.get(), top_.get(), trig_.get(), hits_.get(), notes_.get(),
	                                                                does_.get(), wind_.get(), governor_.get(), depth_.get(),
	                                                                mix_.get(), petals_.get(), ratio_.get(), edge_.get() }) {
		addChild(f);
	}

	// THE HEAD'S OCCUPANTS — `ClipCard`'s, word for word.
	onMouseDown() = [this](const visage::MouseEvent& e) {
		noteCardPress(e);
		if (slotMenuAt(e.position)) {
			pressSlotMenu();
		}
		else if (const auto nowOn = enablePressAt(e.position)) {
			if (notifier_ != nullptr) {
				notifier_->say(*nowOn ? "Pinwheel on" : "Pinwheel off");
			}
		}
	};
}

DeviceControl& PinwheelCard::control(pw::Param p) const {
	const size_t i = static_cast<size_t>(p);
	if (controls_[i] == nullptr) {
		controls_[i] = std::make_unique<DeviceControl>(host_, device_, pw::kDescriptor, i, mod_, history_);
	}
	return *controls_[i];
}

device::Modulatable* PinwheelCard::enableModulatable() {
	return &control(pw::Param::Enabled);
}

bool PinwheelCard::headEnabled() const {
	return control(pw::Param::Enabled).value() >= 0.5;
}

void PinwheelCard::setModulation(ModState* mod, EditHistory* history) {
	mod_ = mod;
	history_ = history;
	for (Knob* k : { wind_.get(), governor_.get(), depth_.get(), mix_.get() }) {
		k->setModulation(mod, history);
	}
	for (size_t i = 0; i < static_cast<size_t>(pw::Param::kCount); ++i) {
		control(static_cast<pw::Param>(i)).setModulation(mod, history);
	}
	view_->refreshWatch(); // after the adapters: the picture finds the state through them
}

float PinwheelCard::laneHeightAt(float cardWidth) const {
	return folded() ? foldedHeight() : openHeight() + outputStripHeightAt(cardWidth);
}

float PinwheelCard::laneExtent(float cross) const {
	if (folded()) {
		return kCardHeadHeight;
	}
	return FxCard::laneExtent(cross);
}

void PinwheelCard::resized() { layOut(); }
void PinwheelCard::foldedChanged() { layOut(); }

int PinwheelCard::stateKey() const {
	// SPINNER 1's ROTOR decides whether its Ratio is shown.
	return static_cast<int>(std::lround(host_.fieldAt(device_, static_cast<size_t>(pw::spinnerParam(0, pw::Field::Rotor)))));
}

void PinwheelCard::layOut() {
	const bool open = !folded();
	laidOutKey_ = stateKey();
	const float left = bodyLeft() + kPad;
	const float width = std::max(0.0f, bodyWidth() - 2.0f * kPad);
	const float top = kSlotHeadHeight + 4.0f;

	// THE BOTTOM ROWS FIRST (from the body's foot up): spinner 1's Edge, its boxes, then the knobs. The square takes the
	// rest, as wide as its column of controls leaves the body (the card is narrower than it is tall, so width decides).
	const float bottom = ownFrame().body.bottom() - kPad;
	const float edgeY = bottom - kPillHeight;
	const float boxesY = edgeY - kRowGap - ValueBox::kHeight;
	const float knobsY = boxesY - kRowGap - kCellHeight;
	const float side = std::max(0.0f, std::min(width - kColumnWidth - kRowGap, knobsY - kRowGap - top));
	view_->setBounds(left, top, side, side);

	// THE COLUMN BESIDE IT.
	const float colX = left + width - kColumnWidth;
	float y = top;
	top_->setBounds(colX, y, kColumnWidth, ValueBox::kHeight);
	y += ValueBox::kHeight + kStackGap;
	trig_->setBounds(colX + 0.5f * (kColumnWidth - TrigPad::kDiameter), y, TrigPad::kDiameter, TrigPad::kDiameter);
	y += TrigPad::kDiameter + kStackGap;
	hits_->setBounds(colX + 2.0f, y, kColumnWidth - 4.0f, SwitchChip::kHeight);
	y += SwitchChip::kHeight + kStackGap;
	notes_->setBounds(colX + 2.0f, y, kColumnWidth - 4.0f, SwitchChip::kHeight);

	const float cell = width / static_cast<float>(kCells);
	Knob* row[kCells] = { wind_.get(), governor_.get(), depth_.get(), mix_.get() };
	for (size_t i = 0; i < kCells; ++i) {
		row[i]->setBounds(left + cell * static_cast<float>(i), knobsY, cell, kCellHeight);
	}
	NameChip::place(*governor_, *steps_);
	NameChip::place(*depth_, *on_);
	NameChip::place(*mix_, *dub_);

	// SPINNER 1's ROW: Does, Petals, Ratio (Geared only); and its Edge, a pill as wide as the body.
	const float third = (width - 2.0f * kStackGap) / 3.0f;
	does_->setBounds(left, boxesY, third, ValueBox::kHeight);
	petals_->setBounds(left + third + kStackGap, boxesY, third, ValueBox::kHeight);
	ratio_->setBounds(left + 2.0f * (third + kStackGap), boxesY, third, ValueBox::kHeight);
	edge_->setBounds(left, edgeY, width, kPillHeight);
	const bool geared = laidOutKey_ == static_cast<int>(pw::Rotor::Geared);
	for (visage::Frame* f : std::initializer_list<visage::Frame*> { view_.get(), top_.get(), trig_.get(), hits_.get(), notes_.get(),
	                                                                does_.get(), wind_.get(), governor_.get(), depth_.get(),
	                                                                mix_.get(), petals_.get(), edge_.get() }) {
		f->setVisible(open);
	}
	ratio_->setVisible(open && geared); // the Ratio's gate: Geared
	refreshGreys();
}

void PinwheelCard::refreshGreys() {
	// STEPS IS HEARD ONLY WITH THE GOVERNOR UP; SPINNER 1's CONTROLS ONLY WHILE IT IS ON (its "1" chip wakes them).
	steps_->setEnabled(pinwheelStepsHeard(host_, device_));
	const bool on = pinwheelSpinnerOn(host_, device_, 0);
	depth_->setActive(on);
	does_->setEnabled(on);
	petals_->setEnabled(on);
	ratio_->setEnabled(on);
	edge_->setActive(on);
}

bool PinwheelCard::updateContent() {
	bool changed = false;
	if (stateKey() != laidOutKey_) {
		layOut();
		changed = true;
	}
	const bool stepsWas = steps_->enabled();
	const bool onWas = depth_->active();
	refreshGreys();
	if (steps_->enabled() != stepsWas || depth_->active() != onWas) {
		changed = true;
	}
	if (trig_->poll()) {
		changed = true;
	}
	if (view_->refresh()) {
		view_->redraw();
		changed = true;
	}
	if (changed) {
		redraw();
	}
	return changed;
}

void PinwheelCard::drawHeadExtras(visage::Canvas& canvas) {
	drawSlotMenu(canvas, kMuted);
}

void PinwheelCard::drawContent(visage::Canvas& canvas) {
	if (folded()) {
		return;
	}
	// SPINNER 1's CONTROLS IN ITS COLOUR: a frame round each.
	canvas.setColor(withAlpha(PinwheelView::ringColour(0), depth_->active() ? 0.85f : 0.35f));
	for (const visage::Frame* f : std::initializer_list<const visage::Frame*> { does_.get(), depth_.get(), petals_.get(), ratio_.get(),
	                                                                            edge_.get() }) {
		if (f->isVisible()) {
			canvas.roundedRectangleBorder(f->x() - 1.0f, f->y() - 1.0f, f->width() + 2.0f, f->height() + 2.0f, 3.0f, 1.0f);
		}
	}
}

visage::Frame* PinwheelCard::widgetForTest(pw::Param p) const {
	switch (p) {
	case pw::Param::Top: return top_.get();
	case pw::Param::Trig: return trig_.get();
	case pw::Param::FeedHits: return hits_.get();
	case pw::Param::FeedNotes: return notes_.get();
	case pw::Param::Wind: return wind_.get();
	case pw::Param::Governor: return governor_.get();
	case pw::Param::Steps: return steps_.get();
	case pw::Param::Mix: return mix_.get();
	case pw::Param::Dub: return dub_.get();
	default: break;
	}
	for (int k = 0; k < pw::kSpinners; ++k) {
		if (p == pw::spinnerParam(k, pw::Field::Width)) {
			return view_.get();
		}
	}
	if (p == pw::spinnerParam(0, pw::Field::Does)) {
		return does_.get();
	}
	if (p == pw::spinnerParam(0, pw::Field::Depth)) {
		return depth_.get();
	}
	if (p == pw::spinnerParam(0, pw::Field::On)) {
		return on_.get();
	}
	if (p == pw::spinnerParam(0, pw::Field::Petals)) {
		return petals_.get();
	}
	if (p == pw::spinnerParam(0, pw::Field::Ratio)) {
		return ratio_.get();
	}
	if (p == pw::spinnerParam(0, pw::Field::Edge)) {
		return edge_.get();
	}
	return nullptr;
}

} // namespace feathers::ui
