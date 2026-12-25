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


#include "plugin/ui/pinwheel_expanded.h"

#include "plugin/ui/name_chip.h"
#include "plugin/ui/pinwheel_card.h"
#include "plugin/ui/plot_grid.h"
#include "plugin/ui/theme.h"

#include <algorithm>
#include <cmath>

namespace feathers::ui {

namespace pw = fx::pinwheel;

PinwheelExpanded::PinwheelExpanded(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier)
    : host_(host), device_(id), notifier_(notifier) {
	controls_.resize(static_cast<size_t>(pw::Param::kCount));
	view_ = std::make_unique<PinwheelView>(host_, device_, pinwheelWidths([this](pw::Param p) -> DeviceControl& { return control(p); }));
	const auto knob = [&](pw::Param p, const char* caption) {
		auto k = std::make_unique<Knob>(control(p), caption, notifier_);
		k->setFaceDiameter(kKnobDiameter);
		return k;
	};
	const auto chip = [&](pw::Param p, const char* caption) { return std::make_unique<SwitchChip>(control(p), caption); };
	const auto box = [&](pw::Param p, const char* caption) { return std::make_unique<ValueBox>(control(p), caption); };
	// THE SIDE FADERS, mirrored: what pushes the rotor in, and what holds it back.
	windFader_ = std::make_unique<VerticalFader>(control(pw::Param::Wind), "Wind");
	dragFader_ = std::make_unique<VerticalFader>(control(pw::Param::Drag), "Drag");
	if (notifier_ != nullptr) {
		windFader_->setAnnouncer([notifier](const std::string& line) { notifier->say(line); });
		dragFader_->setAnnouncer([notifier](const std::string& line) { notifier->say(line); });
	}
	windMeter_ = std::make_unique<PinwheelMeter>(host_, device_, static_cast<size_t>(pw::Reading::Wind),
	                                             static_cast<float>(pw::kWindMax));
	speedMeter_ = std::make_unique<PinwheelMeter>(host_, device_, static_cast<size_t>(pw::Reading::Speed), PinwheelView::kGaugeTop);
	trig_ = std::make_unique<TrigPad>(control(pw::Param::Trig),
	                                  [&host, id](uint32_t& fires) { return pinwheelGustFires(host, id, fires); });
	hits_ = chip(pw::Param::FeedHits, "Hits");
	notes_ = chip(pw::Param::FeedNotes, "Notes");
	clock_ = chip(pw::Param::FeedClock, "Clock");
	poisson_ = chip(pw::Param::Poisson, "Poisson");
	gust_ = knob(pw::Param::Gust, "Gust");
	breeze_ = knob(pw::Param::Breeze, "Breeze");
	mass_ = box(pw::Param::Mass, "Mass");
	top_ = box(pw::Param::Top, "Top");
	{
		// TOP READS ON THE GRID (1/1 .. 1/32), THEN IN HZ: the device's own text.
		const DeviceControl* adapter = &control(pw::Param::Top);
		top_->setReadoutFormatter([adapter](double at) { return adapter->textAt(at); });
	}
	track_ = chip(pw::Param::Track, "Track");
	governor_ = knob(pw::Param::Governor, "");
	triplet_ = chip(pw::Param::Triplet, "Triplet");
	brake_ = chip(pw::Param::Brake, "Brake");
	doppler_ = knob(pw::Param::Doppler, "Doppler");
	air_ = knob(pw::Param::Air, "Air");
	cutoff_ = knob(pw::Param::FilterCutoff, "Cutoff");
	reso_ = knob(pw::Param::FilterReso, "Reso");
	balance_ = knob(pw::Param::CrushBalance, "Bits/Rate");
	slice_ = box(pw::Param::RepeatSlice, "Slice");
	spread_ = knob(pw::Param::PanSpread, "Spread");
	floor_ = knob(pw::Param::GateFloor, "Floor");
	seed_ = box(pw::Param::Seed, "Seed");
	rate_ = box(pw::Param::Rate, "Clock");
	hpWet_ = std::make_unique<FaderPill>(control(pw::Param::HpWet), "HP");
	subThru_ = chip(pw::Param::SubThru, "Sub Thru");
	mix_ = knob(pw::Param::Mix, "");
	static constexpr const char* kNumbers[] = { "1", "2", "3" };
	static constexpr const char* kOffsetNames[] = { "Mass", "Drag", "Top" };
	for (int k = 0; k < pw::kSpinners; ++k) {
		Group& g = spinners_[static_cast<size_t>(k)];
		const auto f = [&](pw::Field field) { return pw::spinnerParam(k, field); };
		g.depth = knob(f(pw::Field::Depth), "");
		g.does = box(f(pw::Field::Does), "Does");
		g.width = knob(f(pw::Field::Width), "Width");
		g.edge = knob(f(pw::Field::Edge), "Edge");
		g.petals = box(f(pw::Field::Petals), "Petals");
		g.rotor = std::make_unique<SegmentedControl>(control(f(pw::Field::Rotor)), registry, pw::kRotorNames, notifier_);
		g.ratio = box(f(pw::Field::Ratio), "Ratio");
		const pw::Field offsets[] = { pw::Field::MassOff, pw::Field::DragOff, pw::Field::TopOff };
		for (size_t o = 0; o < 3; ++o) {
			g.offsets[o] = std::make_unique<FaderPill>(control(f(offsets[o])), kOffsetNames[o]);
		}
		// SPINNER k's ON IS ITS DEPTH's NAME: a chip reading its number, lit while it is on.
		g.on = NameChip::attach(*g.depth, control(f(pw::Field::On)), kNumbers[k]);
		for (visage::Frame* fr : std::initializer_list<visage::Frame*> { g.depth.get(), g.does.get(), g.width.get(),
		                                                                 g.edge.get(), g.petals.get(), g.rotor.get(), g.ratio.get(),
		                                                                 g.offsets[0].get(), g.offsets[1].get(), g.offsets[2].get() }) {
			addChild(fr);
		}
	}
	// THE GOVERNOR's AND MIX's NAMES ARE SWITCHES (`NameChip`): Governor or Steps, Mix or Dub.
	steps_ = NameChip::attach(*governor_, control(pw::Param::Steps), "Governor");
	dub_ = NameChip::attach(*mix_, control(pw::Param::Dub), "Mix");
	for (visage::Frame* fr : std::initializer_list<visage::Frame*> {
	         view_.get(), windFader_.get(), dragFader_.get(), windMeter_.get(), speedMeter_.get(), trig_.get(), hits_.get(),
	         notes_.get(), clock_.get(), poisson_.get(), gust_.get(), breeze_.get(), mass_.get(), top_.get(), track_.get(),
	         governor_.get(), triplet_.get(), brake_.get(), doppler_.get(), air_.get(), cutoff_.get(), reso_.get(), balance_.get(),
	         slice_.get(), spread_.get(), floor_.get(), seed_.get(), rate_.get(), hpWet_.get(), subThru_.get(), mix_.get() }) {
		addChild(fr);
	}
}

DeviceControl& PinwheelExpanded::control(pw::Param p) const {
	const size_t i = static_cast<size_t>(p);
	if (controls_[i] == nullptr) {
		controls_[i] = std::make_unique<DeviceControl>(host_, device_, pw::kDescriptor, i, nullptr, nullptr);
	}
	return *controls_[i];
}

bool PinwheelExpanded::isLive(pw::Param p) const {
	const device::ParamDesc& d = pw::kParamDescs[static_cast<size_t>(p)];
	if (d.gateControl < 0) {
		return true;
	}
	return device::relevantFor(d, host_.fieldAt(device_, static_cast<size_t>(d.gateControl)));
}

int PinwheelExpanded::stateKey() const {
	// EVERY GATED CONTROL, bit by bit: a change that changes what is shown relays the window.
	int key = 0;
	int bit = 0;
	for (const pw::Param p : { pw::Param::Poisson, pw::Param::Triplet }) {
		key |= (isLive(p) ? 1 : 0) << bit++;
	}
	for (int k = 0; k < pw::kSpinners; ++k) {
		key |= (isLive(pw::spinnerParam(k, pw::Field::Ratio)) ? 1 : 0) << bit++;
	}
	return key;
}

void PinwheelExpanded::modulationBound(ModState* mod, EditHistory* history) {
	for (Knob* k : { gust_.get(), breeze_.get(), governor_.get(), doppler_.get(), air_.get(), cutoff_.get(), reso_.get(),
	                 balance_.get(), spread_.get(), floor_.get(), mix_.get() }) {
		k->setModulation(mod, history);
	}
	for (Group& g : spinners_) {
		for (Knob* k : { g.depth.get(), g.width.get(), g.edge.get() }) {
			k->setModulation(mod, history);
		}
	}
	for (size_t i = 0; i < static_cast<size_t>(pw::Param::kCount); ++i) {
		control(static_cast<pw::Param>(i)).setModulation(mod, history);
	}
	view_->refreshWatch(); // after the adapters: the picture finds the state through them
}

visage::Point PinwheelExpanded::minimumSize() const {
	const float groups = kLabelHeight + 2.0f * kCellHeight + kStackGap + kRowGap;
	const float rows = kLabelHeight + kCellHeight + kRowGap;
	const float effects = 2.0f * kLabelHeight + kCellHeight + kRowGap;
	const float h = kPad + kFlower + kRowGap + groups + 2.0f * rows + effects + kCellHeight + kPad;
	return { kPad * 2.0f + kContentWidth, h };
}

visage::Point PinwheelExpanded::maximumSize() const {
	const visage::Point natural = minimumSize();
	return { natural.x + 240.0f, natural.y + 160.0f };
}

std::string PinwheelExpanded::title() const {
	return pw::kTraits.name;
}

void PinwheelExpanded::resized() { layOut(); }

void PinwheelExpanded::layOut() {
	laidOutKey_ = stateKey();
	const float left = kPad;
	const float width = std::max(kContentWidth, visage::Frame::width() - 2.0f * kPad);
	float y = kPad;

	// THE PICTURE ROW: Wind | its meter | the flower | the speed's meter | Drag, centred, mirrored.
	const float rowWidth = 2.0f * (kFaderWidth + kFaderGap + PinwheelMeter::kWidth + kFaderGap) + kFlower;
	float x = left + 0.5f * (width - rowWidth);
	windFader_->setBounds(x, y, kFaderWidth, kFlower);
	x += kFaderWidth + kFaderGap;
	windMeter_->setBounds(x, y, PinwheelMeter::kWidth, kFlower);
	x += PinwheelMeter::kWidth + kFaderGap;
	view_->setBounds(x, y, kFlower, kFlower);
	x += kFlower + kFaderGap;
	speedMeter_->setBounds(x, y, PinwheelMeter::kWidth, kFlower);
	x += PinwheelMeter::kWidth + kFaderGap;
	dragFader_->setBounds(x, y, kFaderWidth, kFlower);
	y += kFlower + kRowGap;

	// THE SPINNERS' GROUPS, side by side: row a Depth (its On chip), Does over Reso, Width, Edge; row b Petals, then the
	// rotor (Geared|Free) over its Ratio or its three offsets.
	const float groupsTop = y;
	for (int k = 0; k < pw::kSpinners; ++k) {
		Group& g = spinners_[static_cast<size_t>(k)];
		const float gx = left + static_cast<float>(k) * (kGroupWidth + kGroupGap);
		const float a = groupsTop + kLabelHeight;
		const float b = a + kCellHeight + kStackGap;
		groups_[static_cast<size_t>(k)] = { gx - 4.0f, groupsTop - 2.0f, kGroupWidth + 8.0f, b + kCellHeight - groupsTop + 4.0f };
		g.depth->setBounds(gx, a, kCell, kCellHeight);
		NameChip::place(*g.depth, *g.on);
		g.does->setBounds(gx + kCell + 3.0f, a + 0.5f * (kCellHeight - ValueBox::kHeight), kCell - 6.0f, ValueBox::kHeight);
		g.width->setBounds(gx + 2.0f * kCell, a, kCell, kCellHeight);
		g.edge->setBounds(gx + 3.0f * kCell, a, kCell, kCellHeight);
		g.petals->setBounds(gx + 3.0f, b + 0.5f * (kCellHeight - ValueBox::kHeight), kCell - 6.0f, ValueBox::kHeight);
		{
			const float top = b + 0.5f * (kCellHeight - kSegmentHeight - kStackGap - ValueBox::kHeight);
			const float rx = gx + kCell + 3.0f;
			const float rw = 3.0f * kCell - 6.0f;
			g.rotor->setBounds(rx, top, rw, kSegmentHeight);
			const float lowY = top + kSegmentHeight + kStackGap;
			g.ratio->setBounds(rx, lowY, kCell - 6.0f, ValueBox::kHeight);
			const float pw3 = (rw - 2.0f * kStackGap) / 3.0f;
			for (size_t o = 0; o < 3; ++o) {
				g.offsets[o]->setBounds(rx + static_cast<float>(o) * (pw3 + kStackGap), lowY + 0.5f * (ValueBox::kHeight - kPillHeight),
				                        pw3, kPillHeight);
			}
		}
		g.ratio->setVisible(isLive(pw::spinnerParam(k, pw::Field::Ratio)));
		const pw::Field offsets[] = { pw::Field::MassOff, pw::Field::DragOff, pw::Field::TopOff };
		for (size_t o = 0; o < 3; ++o) {
			g.offsets[o]->setVisible(isLive(pw::spinnerParam(k, offsets[o])));
		}
	}
	y = groupsTop + kLabelHeight + 2.0f * kCellHeight + kStackGap + kRowGap;

	// WIND & FEEDS, and AROUND.
	rowY_ = y;
	y += kLabelHeight;
	const auto pairTop = [&](float rowY) { return rowY + 0.5f * kCellHeight - 0.5f * kStackGap - SwitchChip::kHeight; };
	const auto pairLow = [&](float rowY) { return rowY + 0.5f * kCellHeight + 0.5f * kStackGap; };
	const auto boxY = [&](float rowY) { return rowY + (kCellHeight - ValueBox::kHeight) * 0.5f; };
	const auto chipY = [&](float rowY) { return rowY + (kCellHeight - SwitchChip::kHeight) * 0.5f; };
	trig_->setBounds(left + 0.5f * (kCell - TrigPad::kDiameter), y + 0.5f * (kCellHeight - TrigPad::kDiameter), TrigPad::kDiameter,
	                 TrigPad::kDiameter);
	hits_->setBounds(left + kCell + 4.0f, pairTop(y), kCell - 8.0f, SwitchChip::kHeight);
	notes_->setBounds(left + kCell + 4.0f, pairLow(y), kCell - 8.0f, SwitchChip::kHeight);
	clock_->setBounds(left + 2.0f * kCell + 4.0f, pairTop(y), kCell - 8.0f, SwitchChip::kHeight);
	poisson_->setBounds(left + 2.0f * kCell + 4.0f, pairLow(y), kCell - 8.0f, SwitchChip::kHeight);
	poisson_->setVisible(isLive(pw::Param::Poisson));
	gust_->setBounds(left + 3.0f * kCell, y, kCell, kCellHeight);
	breeze_->setBounds(left + 4.0f * kCell, y, kCell, kCellHeight);
	aroundX_ = left + 5.0f * kCell + kGroupGap;
	doppler_->setBounds(aroundX_, y, kCell, kCellHeight);
	air_->setBounds(aroundX_ + kCell, y, kCell, kCellHeight);
	y += kCellHeight + kRowGap;

	// SPIN: only what you would play — Mass, Top (Track beside it), Governor·Steps (Triplet beside it), Brake.
	spinY_ = y;
	y += kLabelHeight;
	mass_->setBounds(left, boxY(y), kCell - 6.0f, ValueBox::kHeight);
	{
		const float top = y + 0.5f * (kCellHeight - ValueBox::kHeight - kStackGap - SwitchChip::kHeight);
		top_->setBounds(left + kCell, top, kCell - 6.0f, ValueBox::kHeight);
		track_->setBounds(left + kCell + 4.0f, top + ValueBox::kHeight + kStackGap, kCell - 8.0f, SwitchChip::kHeight);
	}
	governor_->setBounds(left + 2.0f * kCell, y, kCell, kCellHeight);
	NameChip::place(*governor_, *steps_);
	triplet_->setBounds(left + 3.0f * kCell + 4.0f, chipY(y), kCell - 8.0f, SwitchChip::kHeight);
	triplet_->setVisible(isLive(pw::Param::Triplet));
	brake_->setBounds(left + 4.0f * kCell + 4.0f, chipY(y), kCell - 8.0f, SwitchChip::kHeight);
	y += kCellHeight + kRowGap;

	// EFFECTS: each effect's shared setting, under its own caption.
	effectsY_ = y;
	y += 2.0f * kLabelHeight;
	float ex = left;
	effectX_[0] = ex;
	cutoff_->setBounds(ex, y, kCell, kCellHeight);
	reso_->setBounds(ex + kCell, y, kCell, kCellHeight);
	ex += 2.0f * kCell + kGroupGap;
	effectX_[1] = ex;
	balance_->setBounds(ex, y, kCell, kCellHeight);
	ex += kCell + kGroupGap;
	effectX_[2] = ex;
	slice_->setBounds(ex + 3.0f, boxY(y), kCell - 6.0f, ValueBox::kHeight);
	ex += kCell + kGroupGap;
	effectX_[3] = ex;
	spread_->setBounds(ex, y, kCell, kCellHeight);
	ex += kCell + kGroupGap;
	effectX_[4] = ex;
	floor_->setBounds(ex, y, kCell, kCellHeight);
	y += kCellHeight + kRowGap;

	// THE MASTER STRIP: Seed and the Clock in one cell, HP and Sub Thru in one cell, and Mix, the one reached for most, last.
	stripY_ = y - 0.5f * kRowGap;
	{
		const float top = y + 0.5f * (kCellHeight - 2.0f * ValueBox::kHeight - kStackGap);
		seed_->setBounds(left, top, kCell - 6.0f, ValueBox::kHeight);
		rate_->setBounds(left, top + ValueBox::kHeight + kStackGap, kCell - 6.0f, ValueBox::kHeight);
	}
	mix_->setBounds(left + width - kCell, y, kCell, kCellHeight);
	NameChip::place(*mix_, *dub_);
	const float hpX = left + width - 2.0f * kCell - kGroupGap;
	const float hpTop = y + 0.5f * (kCellHeight - kPillHeight - kStackGap - SwitchChip::kHeight);
	hpWet_->setBounds(hpX + 2.0f, hpTop, kCell - 4.0f, kPillHeight);
	subThru_->setBounds(hpX + 4.0f, hpTop + kPillHeight + kStackGap, kCell - 8.0f, SwitchChip::kHeight);
	refreshGreys();
}

void PinwheelExpanded::refreshGreys() {
	// GREYED, each because a control on this face would wake it: the Clock box (the Clock feed, or the Governor's one
	// rate), Steps (the Governor), Sub Thru (a filter, and a wet for it to give back to), a spinner's controls (its On).
	rate_->setEnabled(pinwheelClockHeard(host_, device_));
	steps_->setEnabled(pinwheelStepsHeard(host_, device_));
	const bool filtering = host_.fieldAt(device_, static_cast<size_t>(pw::Param::HpWet)) > static_cast<float>(fx::kWetHighpassLog2Min);
	subThru_->setEnabled(filtering && host_.fieldAt(device_, static_cast<size_t>(pw::Param::Mix)) > 0.0f);
	hpWet_->setReadout(control(pw::Param::HpWet).text());
	// EACH EFFECT's SHARED SETTING, heard only while some spinner that is on uses it.
	const auto heard = [&](pw::Does d) { return pinwheelEffectHeard(host_, device_, d); };
	cutoff_->setActive(heard(pw::Does::Filter));
	reso_->setActive(heard(pw::Does::Filter));
	balance_->setActive(heard(pw::Does::Crush));
	slice_->setEnabled(heard(pw::Does::Repeat));
	spread_->setActive(heard(pw::Does::Pan));
	floor_->setActive(heard(pw::Does::Gate));
	for (int k = 0; k < pw::kSpinners; ++k) {
		Group& g = spinners_[static_cast<size_t>(k)];
		const bool on = pinwheelSpinnerOn(host_, device_, k);
		for (Knob* kn : { g.depth.get(), g.width.get(), g.edge.get() }) {
			kn->setActive(on);
		}
		g.does->setEnabled(on);
		g.petals->setEnabled(on);
		g.ratio->setEnabled(on);
		g.rotor->setEnabled(on);
		for (auto& o : g.offsets) {
			o->setActive(on);
		}
	}
}

bool PinwheelExpanded::updateContent() {
	bool relaid = false;
	if (stateKey() != laidOutKey_) {
		layOut();
		redraw();
		relaid = true;
	}
	if (!isVisible()) {
		return false;
	}
	refreshGreys();
	bool changed = relaid;
	if (trig_->poll()) {
		changed = true;
	}
	changed = windMeter_->update() || changed;
	changed = speedMeter_->update() || changed;
	if (view_->refresh()) {
		view_->redraw();
		changed = true;
	}
	if (changed) {
		redraw();
	}
	return changed;
}

void PinwheelExpanded::draw(visage::Canvas& canvas) {
	const visage::Font label = font(kKnobLabelSize);
	// EACH SPINNER's GROUP, framed and captioned in its colour.
	static constexpr const char* kCaptions[] = { "SPINNER 1", "SPINNER 2", "SPINNER 3" };
	for (int k = 0; k < pw::kSpinners; ++k) {
		const visage::Bounds& b = groups_[static_cast<size_t>(k)];
		const uint32_t hue = PinwheelView::ringColour(k);
		const bool on = pinwheelSpinnerOn(host_, device_, k);
		canvas.setColor(withAlpha(hue, on ? 0.6f : 0.25f));
		canvas.roundedRectangleBorder(b.x(), b.y(), b.width(), b.height(), 4.0f, 1.0f);
		canvas.setColor(withAlpha(hue, on ? 1.0f : 0.5f));
		canvas.text(kCaptions[k], label, visage::Font::kLeft, b.x() + 6.0f, b.y() + 2.0f, b.width() - 12.0f, kLabelHeight);
	}
	canvas.setColor(kMuted);
	canvas.text("WIND & FEEDS", label, visage::Font::kLeft, kPad, rowY_, 5.0f * kCell, kLabelHeight);
	canvas.text("AROUND", label, visage::Font::kLeft, aroundX_, rowY_, 2.0f * kCell, kLabelHeight);
	canvas.text("SPIN", label, visage::Font::kLeft, kPad, spinY_, 5.0f * kCell, kLabelHeight);
	canvas.text("EFFECTS", label, visage::Font::kLeft, kPad, effectsY_, 5.0f * kCell, kLabelHeight);
	static constexpr const char* kEffects[] = { "FILTER", "CRUSH", "REPEAT", "PAN", "GATE" };
	static constexpr pw::Does kEffectDoes[] = { pw::Does::Filter, pw::Does::Crush, pw::Does::Repeat, pw::Does::Pan, pw::Does::Gate };
	for (size_t i = 0; i < 5; ++i) {
		canvas.setColor(withAlpha(kMuted, pinwheelEffectHeard(host_, device_, kEffectDoes[i]) ? 1.0f : 0.5f));
		canvas.text(kEffects[i], label, visage::Font::kLeft, effectX_[i], effectsY_ + kLabelHeight, (i == 0 ? 2.0f : 1.0f) * kCell,
		            kLabelHeight);
	}
	canvas.setColor(kMuted);
	canvas.setColor(withAlpha(kLine, plot::kCoarseAlpha));
	canvas.segment(kPad, stripY_, width() - kPad, stripY_, plot::kLineWidth, true);
}

visage::Frame* PinwheelExpanded::widgetForTest(pw::Param p) const {
	switch (p) {
	case pw::Param::FeedHits: return hits_.get();
	case pw::Param::FeedClock: return clock_.get();
	case pw::Param::FeedNotes: return notes_.get();
	case pw::Param::Rate: return rate_.get();
	case pw::Param::Poisson: return poisson_.get();
	case pw::Param::Trig: return trig_.get();
	case pw::Param::Wind: return windFader_.get();
	case pw::Param::Gust: return gust_.get();
	case pw::Param::Breeze: return breeze_.get();
	case pw::Param::Mass: return mass_.get();
	case pw::Param::Drag: return dragFader_.get();
	case pw::Param::Top: return top_.get();
	case pw::Param::Track: return track_.get();
	case pw::Param::Governor: return governor_.get();
	case pw::Param::Steps: return steps_.get();
	case pw::Param::Triplet: return triplet_.get();
	case pw::Param::Brake: return brake_.get();
	case pw::Param::Doppler: return doppler_.get();
	case pw::Param::Air: return air_.get();
	case pw::Param::FilterCutoff: return cutoff_.get();
	case pw::Param::FilterReso: return reso_.get();
	case pw::Param::CrushBalance: return balance_.get();
	case pw::Param::RepeatSlice: return slice_.get();
	case pw::Param::PanSpread: return spread_.get();
	case pw::Param::GateFloor: return floor_.get();
	case pw::Param::HpWet: return hpWet_.get();
	case pw::Param::SubThru: return subThru_.get();
	case pw::Param::Mix: return mix_.get();
	case pw::Param::Dub: return dub_.get();
	case pw::Param::Seed: return seed_.get();
	default: break;
	}
	for (int k = 0; k < pw::kSpinners; ++k) {
		const Group& g = spinners_[static_cast<size_t>(k)];
		const auto is = [&](pw::Field f) { return p == pw::spinnerParam(k, f); };
		if (is(pw::Field::On)) return g.on.get();
		if (is(pw::Field::Rotor)) return g.rotor.get();
		if (is(pw::Field::Ratio)) return g.ratio.get();
		if (is(pw::Field::MassOff)) return g.offsets[0].get();
		if (is(pw::Field::DragOff)) return g.offsets[1].get();
		if (is(pw::Field::TopOff)) return g.offsets[2].get();
		if (is(pw::Field::Petals)) return g.petals.get();
		if (is(pw::Field::Width)) return g.width.get();
		if (is(pw::Field::Edge)) return g.edge.get();
		if (is(pw::Field::Does)) return g.does.get();
		if (is(pw::Field::Depth)) return g.depth.get();
	}
	return nullptr;
}

} // namespace feathers::ui
