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

namespace {
/// THE TABS' NAMES: the rotors' numbers, as their rings' On chips say them.
constexpr const char* const kRotorTabNames[] = { "1", "2", "3" };
static_assert(std::size(kRotorTabNames) == static_cast<size_t>(pw::kRotors));
/// A VIEW CHOICE — not a param: stored nowhere, routed by nothing, counted as no control of the device's.
constexpr device::ParamDesc kRotorTabDesc { .key = "view", .name = "Rotor", .min = 0.0, .max = 2.0, .def = 0.0,
	                                        .stepped = true, .unit = device::Unit::Choice, .names = kRotorTabNames,
	                                        .modulatable = false,
	                                        .tooltip = "Which rotor's controls the card shows — rotor 1, 2 or 3 (a click on its ring too)" };
} // namespace

const device::ParamDesc& PinwheelCard::RotorChoice::desc() const {
	return kRotorTabDesc;
}

void PinwheelCard::RotorChoice::setValue(double value) {
	card_.showRotor(static_cast<int>(std::lround(std::clamp(value, 0.0, static_cast<double>(pw::kRotors - 1)))));
}

std::string PinwheelCard::RotorChoice::text() const {
	return kRotorTabNames[static_cast<size_t>(card_.shown_)];
}

PinwheelCard::PinwheelCard(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier)
    : host_(host), device_(id), notifier_(notifier) {
	controls_.resize(static_cast<size_t>(pw::Param::kCount));
	const auto ctl = [this](pw::Param p) -> DeviceControl& { return control(p); };
	view_ = std::make_unique<PinwheelView>(host_, device_, pinwheelWidths(ctl));
	// A CLICK ON A RING SHOWS ITS ROTOR's TAB (a press on a ring's width handle drags it, as before).
	view_->setOnRingPressed([this](int ring) { tabs_->select(ring); });
	tabs_ = std::make_unique<SegmentedControl>(choice_, registry, kRotorTabNames, notifier_);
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
	mix_ = knob(pw::Param::Mix, "");
	dub_ = NameChip::attach(*mix_, control(pw::Param::Dub), "Mix");
	for (visage::Frame* f : std::initializer_list<visage::Frame*> { view_.get(), tabs_.get(), trig_.get(), hits_.get(), notes_.get(),
	                                                                brake_.get(), wind_.get(), depth_.get(), mix_.get() }) {
		addChild(f);
	}
	// EACH ROTOR's SET, bound to its own params.
	static constexpr const char* kOnNames[] = { "1", "2", "3" };
	for (int k = 0; k < pw::kRotors; ++k) {
		RotorSet& r = rotors_[static_cast<size_t>(k)];
		const auto f = [k](pw::RField field) { return pw::rotorParam(k, field); };
		r.top = std::make_unique<ValueBox>(control(f(pw::RField::Top)), "Top");
		{
			const DeviceControl* adapter = &control(f(pw::RField::Top));
			r.top->setReadoutFormatter([adapter](double at) { return adapter->textAt(at); });
		}
		r.drive = std::make_unique<SwitchChip>(control(f(pw::RField::Drive)), "Drive");
		r.governor = knob(f(pw::RField::Governor), "");
		r.on = std::make_unique<SwitchChip>(control(f(pw::RField::On)), kOnNames[k]);
		r.petals = std::make_unique<ValueBox>(control(f(pw::RField::Petals)), "Petals");
		r.sym = pinwheelSymCell(host_, device_, k, ctl, kKnobDiameter);
		r.edge = std::make_unique<FaderPill>(control(f(pw::RField::Edge)), "Edge");
		r.steps = NameChip::attach(*r.governor, control(f(pw::RField::Steps)), "Governor");
		for (visage::Frame* w : std::initializer_list<visage::Frame*> { r.top.get(), r.drive.get(), r.governor.get(), r.on.get(),
		                                                                r.petals.get(), r.sym.get(), r.edge.get() }) {
			addChild(w);
		}
	}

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

void PinwheelCard::showRotor(int rotor) {
	const int k = std::clamp(rotor, 0, pw::kRotors - 1);
	if (k == shown_) {
		return;
	}
	shown_ = k;
	layOut();
	redraw();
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
	for (Knob* k : { wind_.get(), depth_.get(), mix_.get() }) {
		k->setModulation(mod, history);
	}
	for (RotorSet& r : rotors_) {
		r.governor->setModulation(mod, history);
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

	const float bottom = ownFrame().body.bottom() - kPad;
	const float edgeY = bottom - kPillHeight;
	const float symY = edgeY - kRowGap - kCellHeight;
	const float knobsY = symY - kRowGap - kCellHeight;
	const float side = std::max(0.0f, std::min(width - kColumnWidth - kRowGap, knobsY - kRowGap - top));
	view_->setBounds(left, top, side, side);

	// THE ROTOR TABS, at the bottom row's left; the shown rotor's Edge beside them.
	tabs_->setBounds(left, edgeY, kTabsWidth, kPillHeight - 3.0f);
	const float edgeX = left + kTabsWidth + kStackGap;

	const float colX = left + width - kColumnWidth;
	const float column = ValueBox::kHeight + TrigPad::kDiameter + 3.0f * SwitchChip::kHeight + 4.0f * kColumnGap;
	const bool driveFits = column + SwitchChip::kHeight + kColumnGap <= side;
	float y = top;
	const float topY = y;
	y += ValueBox::kHeight + kColumnGap;
	const float driveY = y;
	if (driveFits) {
		y += SwitchChip::kHeight + kColumnGap;
	}
	trig_->setBounds(colX + 0.5f * (kColumnWidth - TrigPad::kDiameter), y, TrigPad::kDiameter, TrigPad::kDiameter);
	y += TrigPad::kDiameter + kColumnGap;
	hits_->setBounds(colX + 2.0f, y, kColumnWidth - 4.0f, SwitchChip::kHeight);
	y += SwitchChip::kHeight + kColumnGap;
	notes_->setBounds(colX + 2.0f, y, kColumnWidth - 4.0f, SwitchChip::kHeight);
	brake_->setBounds(colX, top + side - SwitchChip::kHeight, kColumnWidth, SwitchChip::kHeight);

	const float cell = width / static_cast<float>(kCells);
	wind_->setBounds(left, knobsY, cell, kCellHeight);
	depth_->setBounds(left + cell, knobsY, cell, kCellHeight);
	mix_->setBounds(left + 3.0f * cell, knobsY, cell, kCellHeight);
	NameChip::place(*mix_, *dub_);

	const float chipW = 22.0f;
	const float petalsX = left + chipW + kStackGap;
	const float petalsW = 46.0f;
	const float symX = petalsX + petalsW + kStackGap;
	// EVERY ROTOR's SET IN THE SAME CELLS; only the shown one is visible.
	for (int k = 0; k < pw::kRotors; ++k) {
		RotorSet& r = rotors_[static_cast<size_t>(k)];
		const bool shown = open && k == shown_;
		r.top->setBounds(colX, topY, kColumnWidth, ValueBox::kHeight);
		r.drive->setBounds(colX + 2.0f, driveY, kColumnWidth - 4.0f, SwitchChip::kHeight);
		r.governor->setBounds(left + 2.0f * cell, knobsY, cell, kCellHeight);
		NameChip::place(*r.governor, *r.steps);
		r.on->setBounds(left, symY + 0.5f * (kCellHeight - SwitchChip::kHeight), chipW, SwitchChip::kHeight);
		r.petals->setBounds(petalsX, symY + 0.5f * (kCellHeight - ValueBox::kHeight), petalsW, ValueBox::kHeight);
		r.sym->setBounds(symX, symY, left + width - symX, kCellHeight);
		r.edge->setBounds(edgeX, edgeY, left + width - edgeX, kPillHeight);
		for (visage::Frame* w : std::initializer_list<visage::Frame*> { r.top.get(), r.governor.get(), r.on.get(), r.petals.get(),
		                                                                r.sym.get(), r.edge.get() }) {
			w->setVisible(shown);
		}
		r.drive->setVisible(shown && driveFits);
		if (shown) {
			(void)r.sym->refresh();
		}
	}
	for (visage::Frame* f : std::initializer_list<visage::Frame*> { view_.get(), tabs_.get(), trig_.get(), hits_.get(), notes_.get(),
	                                                                brake_.get(), wind_.get(), depth_.get(), mix_.get() }) {
		f->setVisible(open);
	}
	tabs_->select(shown_);
	refreshGreys();
}

void PinwheelCard::refreshGreys() {
	// EACH ROTOR's SET BY ITS OWN ROTOR: its petals while it is on, its law while that is heard.
	for (int k = 0; k < pw::kRotors; ++k) {
		RotorSet& r = rotors_[static_cast<size_t>(k)];
		const bool on = pinwheelRotorOn(host_, device_, k);
		const bool law = pinwheelLawHeard(host_, device_, k);
		r.petals->setEnabled(on);
		r.sym->setEnabled(on);
		r.edge->setActive(on);
		r.edge->setReadout(control(pw::rotorParam(k, pw::RField::Edge)).text());
		r.top->setEnabled(law);
		r.drive->setEnabled(law);
		r.governor->setActive(law);
		r.steps->setEnabled(pinwheelStepsHeard(host_, device_, k));
	}
}

bool PinwheelCard::updateContent() {
	bool changed = false;
	RotorSet& r = rotors_[static_cast<size_t>(shown_)];
	const bool stepsWas = r.steps->enabled();
	const bool onWas = r.petals->enabled();
	const bool lawWas = r.governor->active();
	// (THE TABS' COLOUR BARS follow each rotor's On through the flower: a ring turning on or off is the picture's own
	// change, `view_->refresh` below, which repaints the card with it.)
	refreshGreys();
	if (r.steps->enabled() != stepsWas || r.petals->enabled() != onWas || r.governor->active() != lawWas) {
		changed = true;
	}
	if (r.sym->refresh()) {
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

visage::Bounds PinwheelCard::tabBar(int rotor) const {
	const visage::Bounds t = tabs_->bounds();
	const float each = t.width() / static_cast<float>(pw::kRotors);
	return { t.x() + each * static_cast<float>(rotor) + 2.0f, t.bottom() + 0.5f, each - 4.0f, 2.0f };
}

void PinwheelCard::drawContent(visage::Canvas& canvas) {
	if (folded()) {
		return;
	}
	// EACH TAB's BAR IN ITS ROTOR's COLOUR, dim while that rotor is off.
	for (int k = 0; k < pw::kRotors; ++k) {
		const visage::Bounds bar = tabBar(k);
		canvas.setColor(withAlpha(PinwheelView::ringColour(k), pinwheelRotorOn(host_, device_, k) ? 0.9f : 0.3f));
		canvas.rectangle(bar.x(), bar.y(), bar.width(), bar.height());
	}
	const RotorSet& r = rotors_[static_cast<size_t>(shown_)];
	canvas.setColor(withAlpha(PinwheelView::ringColour(shown_), r.petals->enabled() ? 0.85f : 0.35f));
	for (const visage::Frame* f : std::initializer_list<const visage::Frame*> { r.on.get(), r.petals.get(), r.sym.get(), r.edge.get() }) {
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
		const RotorSet& r = rotors_[static_cast<size_t>(k)];
		const auto is = [&](pw::RField f) { return pw::rotorParamIndex(k, f) == static_cast<int>(p); };
		if (is(pw::RField::Top)) return r.top.get();
		if (is(pw::RField::Drive)) return r.drive.get();
		if (is(pw::RField::Governor)) return r.governor.get();
		if (is(pw::RField::Steps)) return r.steps.get();
		if (is(pw::RField::On)) return r.on.get();
		if (is(pw::RField::Petals)) return r.petals.get();
		if (is(pw::RField::Edge)) return r.edge.get();
		if (is(pw::RField::SymZone)) return r.sym.get();
		for (const pw::RField f : { pw::RField::SymWidth, pw::RField::SymEdge, pw::RField::SymPhase, pw::RField::SymAsym,
		                           pw::RField::SymTwist }) {
			if (is(f)) {
				return r.sym->boxFor(static_cast<size_t>(p));
			}
		}
	}
	return nullptr;
}

} // namespace feathers::ui
