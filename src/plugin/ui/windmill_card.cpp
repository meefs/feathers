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


#include "plugin/ui/windmill_card.h"

#include "plugin/ui/name_chip.h"
#include "plugin/ui/theme.h"

#include <algorithm>
#include <cmath>

namespace feathers::ui {

namespace wml = fx::windmill;

bool windmillGustFires(const backplane::DeviceHost& host, DeviceInstanceId id, uint32_t& fires) {
	if (host.readingCountAt(id) < static_cast<size_t>(wml::Reading::kCount)) {
		return false;
	}
	const float v = host.readingAt(id, static_cast<size_t>(wml::Reading::GustSeq));
	fires = std::isfinite(v) && v >= 0.0f ? static_cast<uint32_t>(std::lround(v)) : 0u;
	return true;
}

bool windmillStepsHeard(const backplane::DeviceHost& host, DeviceInstanceId id) {
	return host.fieldAt(id, static_cast<size_t>(wml::Param::Governor)) > 0.0f;
}

bool windmillClockHeard(const backplane::DeviceHost& host, DeviceInstanceId id) {
	const bool feed = host.fieldAt(id, static_cast<size_t>(wml::Param::FeedClock)) >= 0.5f;
	const bool governed = host.fieldAt(id, static_cast<size_t>(wml::Param::Governor)) > 0.0f
	                      && host.fieldAt(id, static_cast<size_t>(wml::Param::Steps)) < 0.5f;
	return feed || governed;
}

WindmillCard::WindmillCard(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier)
    : host_(host), device_(id), notifier_(notifier) {
	controls_.resize(static_cast<size_t>(wml::Param::kCount));
	shade_ = std::make_unique<SegmentedControl>(control(wml::Param::Shade), registry, wml::kShadeNames, notifier_);
	top_ = std::make_unique<ValueBox>(control(wml::Param::Top), "Top");
	view_ = std::make_unique<WindmillView>(host_, device_);
	const auto knob = [&](wml::Param p, const char* caption) {
		auto k = std::make_unique<Knob>(control(p), caption, notifier_);
		k->setFaceDiameter(kKnobDiameter);
		return k;
	};
	wind_ = knob(wml::Param::Wind, "Wind");
	cut_ = knob(wml::Param::Cut, "Cut");
	governor_ = knob(wml::Param::Governor, "");
	mix_ = knob(wml::Param::Mix, "");
	trig_ = std::make_unique<TrigPad>(control(wml::Param::Trig),
	                                  [&host, id](uint32_t& fires) { return windmillGustFires(host, id, fires); });
	hits_ = std::make_unique<SwitchChip>(control(wml::Param::FeedHits), "Hits");
	notes_ = std::make_unique<SwitchChip>(control(wml::Param::FeedNotes), "Notes");
	edge_ = std::make_unique<FaderPill>(control(wml::Param::Edge), "Edge");
	// THE GOVERNOR's AND MIX's NAMES ARE SWITCHES (`NameChip`): Governor or Steps, Mix or Dub.
	steps_ = NameChip::attach(*governor_, control(wml::Param::Steps), "Governor");
	dub_ = NameChip::attach(*mix_, control(wml::Param::Dub), "Mix");
	for (visage::Frame* f : std::initializer_list<visage::Frame*> { shade_.get(), top_.get(), view_.get(), wind_.get(), cut_.get(),
	                                                                governor_.get(), mix_.get(), trig_.get(), hits_.get(),
	                                                                notes_.get(), edge_.get() }) {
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
				notifier_->say(*nowOn ? "Windmill on" : "Windmill off");
			}
		}
	};
}

DeviceControl& WindmillCard::control(wml::Param p) const {
	const size_t i = static_cast<size_t>(p);
	if (controls_[i] == nullptr) {
		controls_[i] = std::make_unique<DeviceControl>(host_, device_, wml::kDescriptor, i, mod_, history_);
	}
	return *controls_[i];
}

device::Modulatable* WindmillCard::enableModulatable() {
	return &control(wml::Param::Enabled);
}

bool WindmillCard::headEnabled() const {
	return control(wml::Param::Enabled).value() >= 0.5;
}

void WindmillCard::setModulation(ModState* mod, EditHistory* history) {
	mod_ = mod;
	history_ = history;
	for (Knob* k : { wind_.get(), cut_.get(), governor_.get(), mix_.get() }) {
		k->setModulation(mod, history);
	}
	for (size_t i = 0; i < static_cast<size_t>(wml::Param::kCount); ++i) {
		control(static_cast<wml::Param>(i)).setModulation(mod, history);
	}
}

float WindmillCard::laneHeightAt(float cardWidth) const {
	// THE OUTPUTS FOOT (Chop, Spin, Speed: the mill is a modulation source) is added under a whole unit's body, as
	// Chorus's is, so the mill keeps the room Wax's candle has.
	return folded() ? foldedHeight() : openHeight() + outputStripHeightAt(cardWidth);
}

float WindmillCard::laneExtent(float cross) const {
	if (folded()) {
		return kCardHeadHeight;
	}
	return FxCard::laneExtent(cross);
}

void WindmillCard::resized() { layOut(); }
void WindmillCard::foldedChanged() { layOut(); }

void WindmillCard::layOut() {
	const bool open = !folded();
	const float left = bodyLeft() + kPad;
	const float width = std::max(0.0f, bodyWidth() - 2.0f * kPad);

	// ROW 1 — Shade, and Top at the row's end. `setBounds` unconditionally (CLAUDE.md's DPI rule).
	float y = kSlotHeadHeight + 4.0f;
	shade_->setBounds(left, y + 0.5f * (ValueBox::kHeight - kSegmentHeight), std::max(0.0f, width - kTopWidth - kRowGap),
	                  kSegmentHeight);
	top_->setBounds(left + width - kTopWidth, y, kTopWidth, ValueBox::kHeight);
	y += ValueBox::kHeight + kRowGap;

	// THE ROWS UNDER THE HERO, from the bottom up: what gusts it and the Edge, then the knobs. The picture takes the rest.
	const float bottom = ownFrame().body.bottom() - kPad;
	const float lightsY = bottom - ValueBox::kHeight;
	const float knobsY = lightsY - kRowGap - kCellHeight;
	view_->setBounds(left, y, width, std::max(0.0f, knobsY - kRowGap - y));
	const float cell = width / static_cast<float>(kCells);
	Knob* row[kCells] = { wind_.get(), cut_.get(), governor_.get(), mix_.get() };
	for (size_t i = 0; i < kCells; ++i) {
		row[i]->setBounds(left + cell * static_cast<float>(i), knobsY, cell, kCellHeight);
	}
	NameChip::place(*governor_, *steps_);
	NameChip::place(*mix_, *dub_);

	trig_->setBounds(left + 0.5f * (kPadCell - TrigPad::kDiameter), lightsY + 0.5f * (ValueBox::kHeight - TrigPad::kDiameter),
	                 TrigPad::kDiameter, TrigPad::kDiameter);
	const float chipsY = lightsY + 0.5f * (ValueBox::kHeight - SwitchChip::kHeight);
	SwitchChip* feeds[] = { hits_.get(), notes_.get() };
	for (size_t i = 0; i < 2; ++i) {
		feeds[i]->setBounds(left + kPadCell + 4.0f + static_cast<float>(i) * (kFeedChipWidth + 4.0f), chipsY, kFeedChipWidth,
		                    SwitchChip::kHeight);
	}
	const float edgeX = left + kPadCell + 4.0f + 2.0f * (kFeedChipWidth + 4.0f) + 4.0f;
	edge_->setBounds(edgeX, lightsY + 0.5f * (ValueBox::kHeight - kPillHeight), std::max(0.0f, left + width - edgeX), kPillHeight);
	for (visage::Frame* f : std::initializer_list<visage::Frame*> { shade_.get(), top_.get(), view_.get(), wind_.get(), cut_.get(),
	                                                                governor_.get(), mix_.get(), trig_.get(), hits_.get(),
	                                                                notes_.get(), edge_.get() }) {
		f->setVisible(open);
	}
	refreshSteps();
}

void WindmillCard::refreshSteps() {
	// STEPS IS HEARD ONLY WITH THE GOVERNOR UP: else its chip greyed, the knob beside it waking it.
	steps_->setEnabled(windmillStepsHeard(host_, device_));
}

bool WindmillCard::updateContent() {
	bool changed = false;
	const bool stepsWas = steps_->enabled();
	refreshSteps();
	if (steps_->enabled() != stepsWas) {
		changed = true;
	}
	if (trig_->poll()) {
		changed = true;
	}
	if (view_->refresh()) {
		view_->redraw();
		changed = true;
	}
	// **ASK FOR THE FRAME HERE — returning true is the report, not the delivery** (`InjectCard::updateContent`).
	if (changed) {
		redraw();
	}
	return changed;
}

void WindmillCard::drawHeadExtras(visage::Canvas& canvas) {
	drawSlotMenu(canvas, kMuted);
}

void WindmillCard::drawContent(visage::Canvas&) {}

visage::Frame* WindmillCard::widgetForTest(wml::Param p) const {
	switch (p) {
	case wml::Param::Shade: return shade_.get();
	case wml::Param::Top: return top_.get();
	case wml::Param::Wind: return wind_.get();
	case wml::Param::Cut: return cut_.get();
	case wml::Param::Governor: return governor_.get();
	case wml::Param::Steps: return steps_.get();
	case wml::Param::Mix: return mix_.get();
	case wml::Param::Dub: return dub_.get();
	case wml::Param::Trig: return trig_.get();
	case wml::Param::FeedHits: return hits_.get();
	case wml::Param::FeedNotes: return notes_.get();
	case wml::Param::Edge: return edge_.get();
	default: return nullptr;
	}
}

} // namespace feathers::ui
