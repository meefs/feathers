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


#include "plugin/ui/windmill_expanded.h"

#include "plugin/ui/name_chip.h"
#include "plugin/ui/plot_grid.h"
#include "plugin/ui/theme.h"
#include "plugin/ui/windmill_card.h"

#include <algorithm>
#include <cmath>

namespace feathers::ui {

namespace wml = fx::windmill;

WindmillExpanded::WindmillExpanded(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier)
    : host_(host), device_(id), notifier_(notifier) {
	controls_.resize(static_cast<size_t>(wml::Param::kCount));
	view_ = std::make_unique<WindmillView>(host_, device_);
	const auto knob = [&](wml::Param p, const char* caption) {
		auto k = std::make_unique<Knob>(control(p), caption, notifier_);
		k->setFaceDiameter(kKnobDiameter);
		return k;
	};
	const auto chip = [&](wml::Param p, const char* caption) { return std::make_unique<SwitchChip>(control(p), caption); };
	trig_ = std::make_unique<TrigPad>(control(wml::Param::Trig),
	                                  [&host, id](uint32_t& fires) { return windmillGustFires(host, id, fires); });
	hits_ = chip(wml::Param::FeedHits, "Hits");
	notes_ = chip(wml::Param::FeedNotes, "Notes");
	clock_ = chip(wml::Param::FeedClock, "Clock");
	poisson_ = chip(wml::Param::Poisson, "Poisson");
	wind_ = knob(wml::Param::Wind, "Wind");
	gust_ = knob(wml::Param::Gust, "Gust");
	breeze_ = knob(wml::Param::Breeze, "Breeze");
	circle_ = knob(wml::Param::Circle, "Circle");
	doppler_ = knob(wml::Param::Doppler, "Doppler");
	whoosh_ = knob(wml::Param::Whoosh, "Whoosh");
	creak_ = knob(wml::Param::Creak, "Creak");
	mass_ = std::make_unique<ValueBox>(control(wml::Param::Mass), "Mass");
	drag_ = knob(wml::Param::Drag, "Drag");
	top_ = std::make_unique<ValueBox>(control(wml::Param::Top), "Top");
	track_ = chip(wml::Param::Track, "Track");
	governor_ = knob(wml::Param::Governor, "");
	triplet_ = chip(wml::Param::Triplet, "Triplet");
	brake_ = chip(wml::Param::Brake, "Brake");
	sails_ = std::make_unique<ValueBox>(control(wml::Param::Sails), "Sails");
	cut_ = knob(wml::Param::Cut, "Cut");
	width_ = knob(wml::Param::Width, "Width");
	edge_ = knob(wml::Param::Edge, "Edge");
	shade_ = std::make_unique<SegmentedControl>(control(wml::Param::Shade), registry, wml::kShadeNames, notifier_);
	reso_ = std::make_unique<FaderPill>(control(wml::Param::Reso), "Reso");
	seed_ = std::make_unique<ValueBox>(control(wml::Param::Seed), "Seed");
	rate_ = std::make_unique<ValueBox>(control(wml::Param::Rate), "Clock");
	// HP AND SUB THRU IN ONE CELL (the UI guide's rule): the corner a fader pill with its hertz at its end, the chip under it.
	hpWet_ = std::make_unique<FaderPill>(control(wml::Param::HpWet), "HP");
	subThru_ = chip(wml::Param::SubThru, "Sub Thru");
	mix_ = knob(wml::Param::Mix, "");
	// THE GOVERNOR's AND MIX's NAMES ARE SWITCHES (`NameChip`): Governor or Steps, Mix or Dub.
	steps_ = NameChip::attach(*governor_, control(wml::Param::Steps), "Governor");
	dub_ = NameChip::attach(*mix_, control(wml::Param::Dub), "Mix");
	for (visage::Frame* f : std::initializer_list<visage::Frame*> {
	         view_.get(), trig_.get(), hits_.get(), notes_.get(), clock_.get(), poisson_.get(), wind_.get(), gust_.get(),
	         breeze_.get(), circle_.get(), doppler_.get(), whoosh_.get(), creak_.get(), mass_.get(), drag_.get(), top_.get(),
	         track_.get(), governor_.get(), triplet_.get(), brake_.get(), sails_.get(), cut_.get(), width_.get(), edge_.get(),
	         shade_.get(), reso_.get(), seed_.get(), rate_.get(), hpWet_.get(), subThru_.get(), mix_.get() }) {
		addChild(f);
	}
}

DeviceControl& WindmillExpanded::control(wml::Param p) const {
	const size_t i = static_cast<size_t>(p);
	if (controls_[i] == nullptr) {
		controls_[i] = std::make_unique<DeviceControl>(host_, device_, wml::kDescriptor, i, nullptr, nullptr);
	}
	return *controls_[i];
}

bool WindmillExpanded::isLive(wml::Param p) const {
	const device::ParamDesc& d = wml::kParamDescs[static_cast<size_t>(p)];
	if (d.gateControl < 0) {
		return true;
	}
	return device::relevantFor(d, host_.fieldAt(device_, static_cast<size_t>(d.gateControl)));
}

int WindmillExpanded::stateKey() const {
	// EVERY GATED CONTROL, bit by bit: a change that changes what is shown relays the window.
	int key = 0;
	int bit = 0;
	for (const wml::Param p : { wml::Param::Poisson, wml::Param::Triplet, wml::Param::Reso }) {
		key |= (isLive(p) ? 1 : 0) << bit++;
	}
	return key;
}

void WindmillExpanded::modulationBound(ModState* mod, EditHistory* history) {
	for (Knob* k : { wind_.get(), gust_.get(), breeze_.get(), circle_.get(), doppler_.get(), whoosh_.get(), creak_.get(),
	                 drag_.get(), governor_.get(), cut_.get(), width_.get(), edge_.get(), mix_.get() }) {
		k->setModulation(mod, history);
	}
	for (size_t i = 0; i < static_cast<size_t>(wml::Param::kCount); ++i) {
		control(static_cast<wml::Param>(i)).setModulation(mod, history);
	}
}

visage::Point WindmillExpanded::minimumSize() const {
	const float h = kPad + kPictureHeight + kRowGap + 2.0f * (kLabelHeight + kCellHeight + kRowGap) + kCellHeight + kPad;
	return { kPad * 2.0f + kContentWidth, h };
}

visage::Point WindmillExpanded::maximumSize() const {
	const visage::Point natural = minimumSize();
	return { natural.x + 240.0f, natural.y + 160.0f };
}

std::string WindmillExpanded::title() const {
	return wml::kTraits.name;
}

void WindmillExpanded::resized() { layOut(); }

void WindmillExpanded::layOut() {
	laidOutKey_ = stateKey();
	const float left = kPad;
	const float width = std::max(kContentWidth, visage::Frame::width() - 2.0f * kPad);
	float y = kPad;

	// THE HERO, as wide as the window and as tall as the rows below leave it.
	const float below = kRowGap + 2.0f * (kLabelHeight + kCellHeight + kRowGap) + kCellHeight + kPad;
	const float pictureHeight = std::max(kPictureHeight, height() - y - below);
	view_->setBounds(left, y, width, pictureHeight);
	y += pictureHeight + kRowGap;

	// TWO IN A CELL: the upper above the middle and the lower below it, kStackGap apart.
	const auto pairTop = [&](float rowY) { return rowY + 0.5f * kCellHeight - 0.5f * kStackGap - SwitchChip::kHeight; };
	const auto pairLow = [&](float rowY) { return rowY + 0.5f * kCellHeight + 0.5f * kStackGap; };
	const auto boxY = [&](float rowY) { return rowY + (kCellHeight - ValueBox::kHeight) * 0.5f; };

	// WIND: what turns the mill — the Trig, Marble Run's feeds (Hits and Notes in one cell, Clock and its Poisson in the
	// next), the sound's push, a gust's shove, the breeze. AROUND YOU. THE MILL's SOUND.
	row1Y_ = y;
	y += kLabelHeight;
	trig_->setBounds(left + 0.5f * (kCell - TrigPad::kDiameter), y + 0.5f * (kCellHeight - TrigPad::kDiameter),
	                 TrigPad::kDiameter, TrigPad::kDiameter);
	hits_->setBounds(left + kCell + 4.0f, pairTop(y), kCell - 8.0f, SwitchChip::kHeight);
	notes_->setBounds(left + kCell + 4.0f, pairLow(y), kCell - 8.0f, SwitchChip::kHeight);
	clock_->setBounds(left + 2.0f * kCell + 4.0f, pairTop(y), kCell - 8.0f, SwitchChip::kHeight);
	poisson_->setBounds(left + 2.0f * kCell + 4.0f, pairLow(y), kCell - 8.0f, SwitchChip::kHeight);
	poisson_->setVisible(isLive(wml::Param::Poisson));
	wind_->setBounds(left + 3.0f * kCell, y, kCell, kCellHeight);
	gust_->setBounds(left + 4.0f * kCell, y, kCell, kCellHeight);
	breeze_->setBounds(left + 5.0f * kCell, y, kCell, kCellHeight);
	aroundX_ = left + 6.0f * kCell + kGroupGap;
	circle_->setBounds(aroundX_, y, kCell, kCellHeight);
	doppler_->setBounds(aroundX_ + kCell, y, kCell, kCellHeight);
	soundX_ = aroundX_ + 2.0f * kCell + kGroupGap;
	whoosh_->setBounds(soundX_, y, kCell, kCellHeight);
	creak_->setBounds(soundX_ + kCell, y, kCell, kCellHeight);
	y += kCellHeight + kRowGap;

	// THE MILL: how heavy, how it slows, how fast it can go (and Track under Top), the Governor (its chip Steps), and
	// Triplet over Brake. SAILS: how many, how deep, how wide, how sharp, and what they do (Reso under it).
	row2Y_ = y;
	y += kLabelHeight;
	mass_->setBounds(left, boxY(y), kCell - 6.0f, ValueBox::kHeight);
	drag_->setBounds(left + kCell, y, kCell, kCellHeight);
	{
		const float top = y + 0.5f * (kCellHeight - ValueBox::kHeight - kStackGap - SwitchChip::kHeight);
		top_->setBounds(left + 2.0f * kCell, top, kCell - 6.0f, ValueBox::kHeight);
		track_->setBounds(left + 2.0f * kCell + 4.0f, top + ValueBox::kHeight + kStackGap, kCell - 8.0f, SwitchChip::kHeight);
	}
	governor_->setBounds(left + 3.0f * kCell, y, kCell, kCellHeight);
	NameChip::place(*governor_, *steps_);
	triplet_->setBounds(left + 4.0f * kCell + 4.0f, pairTop(y), kCell - 8.0f, SwitchChip::kHeight);
	brake_->setBounds(left + 4.0f * kCell + 4.0f, pairLow(y), kCell - 8.0f, SwitchChip::kHeight);
	triplet_->setVisible(isLive(wml::Param::Triplet));
	sailsX_ = left + 5.0f * kCell + kGroupGap;
	sails_->setBounds(sailsX_, boxY(y), kCell - 6.0f, ValueBox::kHeight);
	cut_->setBounds(sailsX_ + kCell, y, kCell, kCellHeight);
	width_->setBounds(sailsX_ + 2.0f * kCell, y, kCell, kCellHeight);
	edge_->setBounds(sailsX_ + 3.0f * kCell, y, kCell, kCellHeight);
	{
		const float x = sailsX_ + 4.0f * kCell + 4.0f;
		const float top = y + 0.5f * (kCellHeight - kSegmentHeight - kStackGap - kPillHeight);
		shade_->setBounds(x, top, kShadeWidth - 8.0f, kSegmentHeight);
		reso_->setBounds(x, top + kSegmentHeight + kStackGap, kShadeWidth - 8.0f, kPillHeight);
	}
	reso_->setVisible(isLive(wml::Param::Reso));
	y += kCellHeight + kRowGap;

	// THE MASTER STRIP: Seed and the Clock in one cell (the Clock is the song's grid step, for the Clock feed and the
	// Governor's one rate), then HP and Sub Thru in one cell, and Mix, the one reached for most, last.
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

void WindmillExpanded::refreshGreys() {
	// GREYED, each because a control on this face would wake it: the Clock box (the Clock feed, or the Governor's one
	// rate), Steps (the Governor), Sub Thru (a filter, and a wet for it to give back to).
	rate_->setEnabled(windmillClockHeard(host_, device_));
	steps_->setEnabled(windmillStepsHeard(host_, device_));
	const bool filtering = host_.fieldAt(device_, static_cast<size_t>(wml::Param::HpWet)) > static_cast<float>(fx::kWetHighpassLog2Min);
	subThru_->setEnabled(filtering && host_.fieldAt(device_, static_cast<size_t>(wml::Param::Mix)) > 0.0f);
	hpWet_->setReadout(control(wml::Param::HpWet).text());
}

bool WindmillExpanded::updateContent() {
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
	if (view_->refresh()) {
		view_->redraw();
		changed = true;
	}
	if (changed) {
		redraw();
	}
	return changed;
}

void WindmillExpanded::draw(visage::Canvas& canvas) {
	canvas.setColor(kMuted);
	const visage::Font label = font(kKnobLabelSize);
	canvas.text("WIND", label, visage::Font::kLeft, kPad, row1Y_, 6.0f * kCell, kLabelHeight);
	canvas.text("AROUND YOU", label, visage::Font::kLeft, aroundX_, row1Y_, 2.0f * kCell, kLabelHeight);
	canvas.text("THE MILL'S SOUND", label, visage::Font::kLeft, soundX_, row1Y_, 2.0f * kCell + kGroupGap, kLabelHeight);
	canvas.text("THE MILL", label, visage::Font::kLeft, kPad, row2Y_, 5.0f * kCell, kLabelHeight);
	canvas.text("SAILS", label, visage::Font::kLeft, sailsX_, row2Y_, 5.0f * kCell, kLabelHeight);
	canvas.setColor(withAlpha(kLine, plot::kCoarseAlpha));
	canvas.segment(kPad, stripY_, width() - kPad, stripY_, plot::kLineWidth, true);
}

visage::Frame* WindmillExpanded::widgetForTest(wml::Param p) const {
	switch (p) {
	case wml::Param::FeedHits: return hits_.get();
	case wml::Param::FeedClock: return clock_.get();
	case wml::Param::FeedNotes: return notes_.get();
	case wml::Param::Rate: return rate_.get();
	case wml::Param::Poisson: return poisson_.get();
	case wml::Param::Trig: return trig_.get();
	case wml::Param::Wind: return wind_.get();
	case wml::Param::Gust: return gust_.get();
	case wml::Param::Breeze: return breeze_.get();
	case wml::Param::Mass: return mass_.get();
	case wml::Param::Drag: return drag_.get();
	case wml::Param::Top: return top_.get();
	case wml::Param::Track: return track_.get();
	case wml::Param::Governor: return governor_.get();
	case wml::Param::Steps: return steps_.get();
	case wml::Param::Triplet: return triplet_.get();
	case wml::Param::Brake: return brake_.get();
	case wml::Param::Sails: return sails_.get();
	case wml::Param::Cut: return cut_.get();
	case wml::Param::Width: return width_.get();
	case wml::Param::Edge: return edge_.get();
	case wml::Param::Shade: return shade_.get();
	case wml::Param::Reso: return reso_.get();
	case wml::Param::Circle: return circle_.get();
	case wml::Param::Doppler: return doppler_.get();
	case wml::Param::Whoosh: return whoosh_.get();
	case wml::Param::Creak: return creak_.get();
	case wml::Param::HpWet: return hpWet_.get();
	case wml::Param::SubThru: return subThru_.get();
	case wml::Param::Mix: return mix_.get();
	case wml::Param::Dub: return dub_.get();
	case wml::Param::Seed: return seed_.get();
	default: return nullptr;
	}
}

} // namespace feathers::ui
