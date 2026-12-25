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

#include "device/modulatable.h"
#include "plugin/ui/name_chip.h"
#include "plugin/ui/theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>

namespace feathers::ui {

namespace pw = fx::pinwheel;

namespace {

float fieldOf(const backplane::DeviceHost& host, DeviceInstanceId id, pw::Param p) {
	return host.fieldAt(id, static_cast<size_t>(p));
}
float rotorField(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor, pw::RField f) {
	return fieldOf(host, id, pw::rotorParam(rotor, f));
}

} // namespace

bool pinwheelGustFires(const backplane::DeviceHost& host, DeviceInstanceId id, uint32_t& fires) {
	if (host.readingCountAt(id) < static_cast<size_t>(pw::Reading::kCount)) {
		return false;
	}
	const float v = host.readingAt(id, static_cast<size_t>(pw::Reading::GustSeq));
	fires = std::isfinite(v) && v >= 0.0f ? static_cast<uint32_t>(std::lround(v)) : 0u;
	return true;
}

bool pinwheelRotorOn(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor) {
	return rotorField(host, id, rotor, pw::RField::On) >= 0.5f;
}

bool pinwheelLawHeard(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor) {
	if (rotor > 0) {
		return pinwheelRotorOn(host, id, rotor) && rotorField(host, id, rotor, pw::RField::Clutch) < 1.0f;
	}
	if (pinwheelRotorOn(host, id, 0) || fieldOf(host, id, pw::Param::Doppler) > 0.0f) {
		return true;
	}
	for (int k = 1; k < pw::kRotors; ++k) {
		if (pinwheelRotorOn(host, id, k) && rotorField(host, id, k, pw::RField::Clutch) > 0.0f) {
			return true;
		}
	}
	return false;
}

bool pinwheelRatioHeard(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor) {
	return rotor > 0 && pinwheelRotorOn(host, id, rotor) && rotorField(host, id, rotor, pw::RField::Clutch) > 0.0f;
}

bool pinwheelStepsHeard(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor) {
	return pinwheelLawHeard(host, id, rotor) && rotorField(host, id, rotor, pw::RField::Governor) > 0.0f;
}

bool pinwheelClockHeard(const backplane::DeviceHost& host, DeviceInstanceId id) {
	if (fieldOf(host, id, pw::Param::FeedClock) >= 0.5f) {
		return true;
	}
	for (int k = 0; k < pw::kRotors; ++k) {
		if (pinwheelStepsHeard(host, id, k) && rotorField(host, id, k, pw::RField::Steps) < 0.5f) {
			return true;
		}
	}
	return false;
}

bool pinwheelEffectHeard(const backplane::DeviceHost& host, DeviceInstanceId id, pw::Effect effect) {
	for (int k = 0; k < pw::kRotors; ++k) {
		if (pinwheelRotorOn(host, id, k) && fieldOf(host, id, pw::effectRoute(effect, k)) >= 0.5f) {
			return true;
		}
	}
	return false;
}

std::string pinwheelNoteNameOf(double hz) {
	if (!(hz > 0.0) || !std::isfinite(hz)) {
		return "\u2014";
	}
	static constexpr const char* kNames[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
	const double midi = 69.0 + 12.0 * std::log2(hz / 440.0);
	const long note = std::lround(midi);
	const long cents = std::lround(100.0 * (midi - static_cast<double>(note)));
	const long pc = ((note % 12) + 12) % 12;
	const long octave = note / 12 - 1 - (note < 0 && note % 12 != 0 ? 1 : 0);
	char out[24];
	std::snprintf(out, sizeof out, "%s%ld %+ld\u00a2", kNames[pc], octave, cents);
	return out;
}

bool pinwheelFilterOn(const backplane::DeviceHost& host, DeviceInstanceId id) {
	return std::lround(fieldOf(host, id, pw::Param::FilterType)) != static_cast<long>(pw::FilterType::Off);
}

std::array<device::Modulatable*, pw::kRotors> pinwheelWidths(const std::function<DeviceControl&(pw::Param)>& control) {
	std::array<device::Modulatable*, pw::kRotors> out {};
	for (int k = 0; k < pw::kRotors; ++k) {
		out[static_cast<size_t>(k)] = &control(pw::rotorParam(k, pw::RField::Width));
	}
	return out;
}

std::unique_ptr<ModeValueCell> pinwheelSymCell(const backplane::DeviceHost& host, DeviceInstanceId id, int rotor,
                                               const std::function<DeviceControl&(pw::Param)>& control, float faceDiameter) {
	std::vector<ZoneSelect::ZoneName> zones;
	for (const char* name : pw::kSymZoneNames) {
		zones.push_back({ name, {}, name });
	}
	const backplane::DeviceHost* h = &host;
	auto cell = std::make_unique<ModeValueCell>(control(pw::rotorParam(rotor, pw::RField::SymZone)), "Symmetry", std::move(zones),
	                                            [h, id](size_t param) {
		                                            const device::ParamDesc& d = pw::kParamDescs[param];
		                                            return d.gateControl < 0
		                                                   || device::relevantFor(d, h->fieldAt(id, static_cast<size_t>(d.gateControl)));
	                                            });
	for (const pw::RField f : { pw::RField::SymWidth, pw::RField::SymEdge, pw::RField::SymPhase, pw::RField::SymAsym,
	                           pw::RField::SymTwist }) {
		const pw::Param p = pw::rotorParam(rotor, f);
		auto box = std::make_unique<ValueBox>(control(p), "");
		box->setCompact(true);
		box->setAccelerated(true);
		cell->addFollower(static_cast<size_t>(p), std::move(box));
	}
	cell->setFaceDiameter(faceDiameter);
	(void)cell->refresh();
	return cell;
}

PinwheelCard::PinwheelCard(backplane::DeviceHost& host, WidgetRegistry&, DeviceInstanceId id, Notifier* notifier)
    : host_(host), device_(id), notifier_(notifier) {
	controls_.resize(static_cast<size_t>(pw::Param::kCount));
	const auto ctl = [this](pw::Param p) -> DeviceControl& { return control(p); };
	const auto r1 = [](pw::RField f) { return pw::rotorParam(0, f); };
	view_ = std::make_unique<PinwheelView>(host_, device_, pinwheelWidths(ctl));
	top_ = std::make_unique<ValueBox>(control(r1(pw::RField::Top)), "Top");
	{
		// TOP READS ON THE GRID (1/1 .. 1/32), THEN IN HZ: the device's own text.
		const DeviceControl* adapter = &control(r1(pw::RField::Top));
		top_->setReadoutFormatter([adapter](double at) { return adapter->textAt(at); });
	}
	drive_ = std::make_unique<SwitchChip>(control(r1(pw::RField::Drive)), "Drive");
	trig_ = std::make_unique<TrigPad>(control(pw::Param::Trig),
	                                  [&host, id](uint32_t& fires) { return pinwheelGustFires(host, id, fires); });
	hits_ = std::make_unique<SwitchChip>(control(pw::Param::FeedHits), "Hits");
	notes_ = std::make_unique<SwitchChip>(control(pw::Param::FeedNotes), "Notes");
	brake_ = std::make_unique<SwitchChip>(control(pw::Param::Brake), "BRAKE");
	const auto knob = [&](pw::Param p, const char* caption) {
		auto k = std::make_unique<Knob>(control(p), caption, notifier_);
		k->setFaceDiameter(kKnobDiameter);
		return k;
	};
	wind_ = knob(pw::Param::Wind, "Wind");
	depth_ = knob(pw::Param::Depth, "Depth");
	governor_ = knob(r1(pw::RField::Governor), "");
	mix_ = knob(pw::Param::Mix, "");
	on_ = std::make_unique<SwitchChip>(control(r1(pw::RField::On)), "1");
	petals_ = std::make_unique<ValueBox>(control(r1(pw::RField::Petals)), "Petals");
	sym_ = pinwheelSymCell(host_, device_, 0, ctl, kKnobDiameter);
	edge_ = std::make_unique<FaderPill>(control(r1(pw::RField::Edge)), "Edge");
	// THE NAMES THAT ARE SWITCHES (`NameChip`): Governor or Steps, Mix or Dub.
	steps_ = NameChip::attach(*governor_, control(r1(pw::RField::Steps)), "Governor");
	dub_ = NameChip::attach(*mix_, control(pw::Param::Dub), "Mix");
	for (visage::Frame* f : std::initializer_list<visage::Frame*> { view_.get(), top_.get(), drive_.get(), trig_.get(), hits_.get(),
	                                                                notes_.get(), brake_.get(), wind_.get(), depth_.get(),
	                                                                governor_.get(), mix_.get(), on_.get(), petals_.get(),
	                                                                sym_.get(), edge_.get() }) {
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
	for (Knob* k : { wind_.get(), depth_.get(), governor_.get(), mix_.get() }) {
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

void PinwheelCard::layOut() {
	const bool open = !folded();
	const float left = bodyLeft() + kPad;
	const float width = std::max(0.0f, bodyWidth() - 2.0f * kPad);
	const float top = kSlotHeadHeight + 4.0f;

	// THE BOTTOM ROWS FIRST (from the body's foot up): rotor 1's Edge, its On, Petals and Symmetry, then the knobs. The
	// square takes the rest, as wide as its column leaves the body (the card is narrower than it is tall: width decides).
	const float bottom = ownFrame().body.bottom() - kPad;
	const float edgeY = bottom - kPillHeight;
	const float symY = edgeY - kRowGap - kCellHeight;
	const float knobsY = symY - kRowGap - kCellHeight;
	const float side = std::max(0.0f, std::min(width - kColumnWidth - kRowGap, knobsY - kRowGap - top));
	view_->setBounds(left, top, side, side);

	// THE COLUMN BESIDE IT: Top, Drive (where it fits), the Trig, Hits, Notes and the Brake.
	const float colX = left + width - kColumnWidth;
	const float column = ValueBox::kHeight + TrigPad::kDiameter + 3.0f * SwitchChip::kHeight + 4.0f * kColumnGap;
	const bool driveFits = column + SwitchChip::kHeight + kColumnGap <= side;
	float y = top;
	top_->setBounds(colX, y, kColumnWidth, ValueBox::kHeight);
	y += ValueBox::kHeight + kColumnGap;
	if (driveFits) {
		drive_->setBounds(colX + 2.0f, y, kColumnWidth - 4.0f, SwitchChip::kHeight);
		y += SwitchChip::kHeight + kColumnGap;
	}
	trig_->setBounds(colX + 0.5f * (kColumnWidth - TrigPad::kDiameter), y, TrigPad::kDiameter, TrigPad::kDiameter);
	y += TrigPad::kDiameter + kColumnGap;
	hits_->setBounds(colX + 2.0f, y, kColumnWidth - 4.0f, SwitchChip::kHeight);
	y += SwitchChip::kHeight + kColumnGap;
	notes_->setBounds(colX + 2.0f, y, kColumnWidth - 4.0f, SwitchChip::kHeight);
	// THE BRAKE AT THE COLUMN's FOOT, level with the square's.
	brake_->setBounds(colX, top + side - SwitchChip::kHeight, kColumnWidth, SwitchChip::kHeight);

	const float cell = width / static_cast<float>(kCells);
	Knob* row[kCells] = { wind_.get(), depth_.get(), governor_.get(), mix_.get() };
	for (size_t i = 0; i < kCells; ++i) {
		row[i]->setBounds(left + cell * static_cast<float>(i), knobsY, cell, kCellHeight);
	}
	NameChip::place(*governor_, *steps_);
	NameChip::place(*mix_, *dub_);

	// ROTOR 1's ROW: its On chip, its Petals, its Symmetry (the mode cell, the rest of the width); and its Edge, a pill.
	const float chipW = 22.0f;
	on_->setBounds(left, symY + 0.5f * (kCellHeight - SwitchChip::kHeight), chipW, SwitchChip::kHeight);
	const float petalsX = left + chipW + kStackGap;
	const float petalsW = 46.0f;
	petals_->setBounds(petalsX, symY + 0.5f * (kCellHeight - ValueBox::kHeight), petalsW, ValueBox::kHeight);
	const float symX = petalsX + petalsW + kStackGap;
	sym_->setBounds(symX, symY, left + width - symX, kCellHeight);
	edge_->setBounds(left, edgeY, width, kPillHeight);
	for (visage::Frame* f : std::initializer_list<visage::Frame*> { view_.get(), top_.get(), trig_.get(), hits_.get(), notes_.get(),
	                                                                brake_.get(), wind_.get(), depth_.get(), governor_.get(),
	                                                                mix_.get(), on_.get(), petals_.get(), sym_.get(), edge_.get() }) {
		f->setVisible(open);
	}
	drive_->setVisible(open && driveFits);
	(void)sym_->refresh();
	refreshGreys();
}

void PinwheelCard::refreshGreys() {
	// ROTOR 1's PETALS WHILE IT IS ON (its "1" chip); ITS LAW WHILE ANYTHING HEARS IT; STEPS WITH ITS GOVERNOR UP.
	const bool on = pinwheelRotorOn(host_, device_, 0);
	const bool law = pinwheelLawHeard(host_, device_, 0);
	petals_->setEnabled(on);
	sym_->setEnabled(on);
	edge_->setActive(on);
	edge_->setReadout(control(pw::rotorParam(0, pw::RField::Edge)).text());
	top_->setEnabled(law);
	drive_->setEnabled(law);
	governor_->setActive(law);
	steps_->setEnabled(pinwheelStepsHeard(host_, device_, 0));
}

bool PinwheelCard::updateContent() {
	bool changed = false;
	const bool stepsWas = steps_->enabled();
	const bool onWas = petals_->enabled();
	const bool lawWas = governor_->active();
	refreshGreys();
	if (steps_->enabled() != stepsWas || petals_->enabled() != onWas || governor_->active() != lawWas) {
		changed = true;
	}
	if (sym_->refresh()) {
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
	// ROTOR 1's CONTROLS IN ITS COLOUR: a frame round each.
	canvas.setColor(withAlpha(PinwheelView::ringColour(0), petals_->enabled() ? 0.85f : 0.35f));
	for (const visage::Frame* f : std::initializer_list<const visage::Frame*> { on_.get(), petals_.get(), sym_.get(), edge_.get() }) {
		if (f->isVisible()) {
			canvas.roundedRectangleBorder(f->x() - 1.0f, f->y() - 1.0f, f->width() + 2.0f, f->height() + 2.0f, 3.0f, 1.0f);
		}
	}
}

visage::Frame* PinwheelCard::widgetForTest(pw::Param p) const {
	switch (p) {
	case pw::Param::Trig: return trig_.get();
	case pw::Param::FeedHits: return hits_.get();
	case pw::Param::FeedNotes: return notes_.get();
	case pw::Param::Brake: return brake_.get();
	case pw::Param::Wind: return wind_.get();
	case pw::Param::Depth: return depth_.get();
	case pw::Param::Mix: return mix_.get();
	case pw::Param::Dub: return dub_.get();
	default: break;
	}
	for (int k = 0; k < pw::kRotors; ++k) {
		if (p == pw::rotorParam(k, pw::RField::Width)) {
			return view_.get();
		}
	}
	const auto is = [&](pw::RField f) { return p == pw::rotorParam(0, f); };
	if (is(pw::RField::Top)) return top_.get();
	if (is(pw::RField::Drive)) return drive_.get();
	if (is(pw::RField::Governor)) return governor_.get();
	if (is(pw::RField::Steps)) return steps_.get();
	if (is(pw::RField::On)) return on_.get();
	if (is(pw::RField::Petals)) return petals_.get();
	if (is(pw::RField::Edge)) return edge_.get();
	if (is(pw::RField::SymZone)) return sym_.get();
	for (const pw::RField f : { pw::RField::SymWidth, pw::RField::SymEdge, pw::RField::SymPhase, pw::RField::SymAsym,
	                           pw::RField::SymTwist }) {
		if (is(f)) {
			return sym_->boxFor(static_cast<size_t>(p));
		}
	}
	return nullptr;
}

} // namespace feathers::ui
