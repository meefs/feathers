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

#include "fx/pinwheel/pinwheel_lanes.h"
#include "plugin/ui/name_chip.h"
#include "plugin/ui/pinwheel_card.h"
#include "plugin/ui/plot_grid.h"
#include "plugin/ui/theme.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace feathers::ui {

namespace pw = fx::pinwheel;

float PinwheelExpanded::effectRowUsedForTest(pw::Effect e) const {
	return effectUsed_[static_cast<size_t>(e)];
}

void PinwheelExpanded::setSettingActive(visage::Frame* w, bool heard) {
	if (auto* k = dynamic_cast<Knob*>(w)) {
		k->setActive(heard);
	}
	else if (auto* b = dynamic_cast<ValueBox*>(w)) {
		b->setEnabled(heard);
	}
	else if (auto* g = dynamic_cast<SegmentedControl*>(w)) {
		g->setEnabled(heard);
	}
	else if (auto* c = dynamic_cast<SwitchChip*>(w)) {
		c->setEnabled(heard);
	}
}

namespace {

/// EACH EFFECT's SETTINGS IN CELLS, by `pw::set::` index (-1 ends a cell): a cell of one is a knob (or a chip, or a box
/// for a stepped choice); a cell of more is a STACK of compact boxes and chips, one over the next.
struct EffectCell {
	std::array<int, 3> sets { -1, -1, -1 };
	bool pills = false; ///< the three as the house PillStack (one cell, three pills and a readout)
	/// BOXES WITHOUT A CAPTION, by place in `sets` (bit i): a two-way choice whose names say what it is ("Flip" or
	/// "Sweep", "12 dB" or "24 dB"), so a compact box can give the caption's room to its value.
	unsigned bare = 0u;
	[[nodiscard]] int count() const { return (sets[0] >= 0) + (sets[1] >= 0) + (sets[2] >= 0); }
};
using EffectCells = std::array<EffectCell, 4>;
constexpr int S(size_t n) { return static_cast<int>(n); }
/// EACH ROW, PACKED: its minor settings three to a pill cell, its choices stacked as boxes and chips; a 22-px knob only for
/// the one setting a row reaches for beside its pills. Repeat, the Filter and Pan 158 px, Crush and Gate 178.
constexpr std::array<EffectCells, pw::kEffects> kEffectCells { {
	// REPEAT: [Slice over Rev] | [Decay, Pitch, Stutter]
	{ { { { S(pw::set::kSlice), S(pw::set::kReverse), -1 } },
	    { { S(pw::set::kDecay), S(pw::set::kPitch), S(pw::set::kStutter) }, true }, {}, {} } },
	// CRUSH: [Bits/Rate, Jitter, Tone] | Fold | Mix ("BITS/RATE" is wider than a small knob's caption room)
	{ { { { S(pw::set::kBalance), S(pw::set::kJitter), S(pw::set::kTone) }, true }, { { S(pw::set::kFold), -1, -1 } },
	    { { S(pw::set::kMix), -1, -1 } }, {} } },
	// FILTER: [Type (a dropdown) over Key over Slope (a bare box)] | [Cutoff, Reso, Drive]
	{ { { { S(pw::set::kType), S(pw::set::kKey), S(pw::set::kSlope) }, false, 1u << 2 },
	    { { S(pw::set::kHz), S(pw::set::kReso), S(pw::set::kDrive) }, true }, {}, {} } },
	// GATE: Inv | [Smooth, Hold, Shape] | Duck
	{ { { { S(pw::set::kInvert), -1, -1 } }, { { S(pw::set::kSmooth), S(pw::set::kHold), S(pw::set::kShape) }, true },
	    { { S(pw::set::kDuck), -1, -1 } }, {} } },
	// PAN: [Spread, Width, Haas] | [Mode] (a bare box, its own stacked cell)
	{ { { { S(pw::set::kSpread), S(pw::set::kWidth), S(pw::set::kHaas) }, true }, { { S(pw::set::kMode), -1, -1 }, false, 1u },
	    {}, {} } },
} };

bool offOn(const device::ParamDesc& d) {
	return d.unit == fx::ParamUnit::Choice && d.names.size() == 2 && std::string_view(d.names[0]) == "Off";
}

rack::InnerChain* laneOf(void* surface) {
	return pw::postLaneOf(surface);
}
/// THE LANE's HOLDER SOURCES BY NAME: Pinwheel's outputs as the outer graph names them.
std::string pinwheelSourceName(size_t index) {
	return index < static_cast<size_t>(pw::Out::kCount) ? pw::kOutputs[index].name : "Source " + std::to_string(index + 1);
}

} // namespace

uint32_t PinwheelExpanded::routeHue(int rotor) {
	return PinwheelView::ringColour(rotor);
}

PinwheelExpanded::PinwheelExpanded(backplane::DeviceHost& host, WidgetRegistry& registry, DeviceInstanceId id, Notifier* notifier)
    : host_(host), device_(id), notifier_(notifier), chainPin_(host) {
	controls_.resize(static_cast<size_t>(pw::Param::kCount));
	const auto ctl = [this](pw::Param p) -> DeviceControl& { return control(p); };
	view_ = std::make_unique<PinwheelView>(host_, device_, pinwheelWidths(ctl));
	const auto knob = [&](pw::Param p, const char* caption) {
		auto k = std::make_unique<Knob>(control(p), caption, notifier_);
		k->setFaceDiameter(kKnobDiameter);
		return k;
	};
	const auto chip = [&](pw::Param p, const char* caption) { return std::make_unique<SwitchChip>(control(p), caption); };
	const auto box = [&](pw::Param p, const char* caption) { return std::make_unique<ValueBox>(control(p), caption); };
	// THE SIDE FADERS: what pushes the rotors in, and how deep every effect goes. Each reads its value in its unit.
	windFader_ = std::make_unique<VerticalFader>(control(pw::Param::Wind), "Wind");
	depthFader_ = std::make_unique<VerticalFader>(control(pw::Param::Depth), "Depth");
	// LEVEL FADERS: both fill up from the bottom, as the card's knobs fill from their minimum (Depth rests at its top and
	// Wind above its middle, and a fill from the rest hung down or grew out of the middle).
	windFader_->setFillFromMinimum(true);
	depthFader_->setFillFromMinimum(true);
	{
		const DeviceControl* wind = &control(pw::Param::Wind);
		const DeviceControl* depth = &control(pw::Param::Depth);
		windFader_->setReadoutFormatter([wind](double at) { return wind->textAt(at); });
		depthFader_->setReadoutFormatter([depth](double at) { return depth->textAt(at); });
	}
	if (notifier_ != nullptr) {
		windFader_->setAnnouncer([notifier](const std::string& line) { notifier->say(line); });
		depthFader_->setAnnouncer([notifier](const std::string& line) { notifier->say(line); });
	}
	windMeter_ = std::make_unique<PinwheelMeter>(host_, device_, static_cast<size_t>(pw::Reading::Wind),
	                                             static_cast<float>(pw::kWindMax));
	speedMeter_ = std::make_unique<PinwheelMeter>(host_, device_, pw::rotorReading(0, pw::RotorReading::Speed), PinwheelView::kGaugeTop);
	brake_ = chip(pw::Param::Brake, "Brake");
	brake_->setPresentation(SwitchChip::Presentation::Pad);
	brake_->setFaceDiameter(kKnobDiameter);
	brakeTime_ = knob(pw::Param::BrakeTime, "Stop");
	crownOn_ = chip(pw::Param::CrownOn, "Crown");
	// THE CROWN's RATIO "n : d", no captions (the tooltips name them), as FM Source's.
	crownNum_ = box(pw::Param::CrownNum, "");
	crownDen_ = box(pw::Param::CrownDen, "");
	crownNum_->setCompact(true);
	crownDen_->setCompact(true);
	crownRatio_ = std::make_unique<FmJoinedCell>(FmJoinedCell::Look::Colon);
	crownRatio_->add(*crownNum_);
	crownRatio_->add(*crownDen_);
	crownDepth_ = knob(pw::Param::CrownDepth, "Depth");
	crownGlide_ = std::make_unique<FaderPill>(control(pw::Param::CrownGlide), "Glide");
	trig_ = std::make_unique<TrigPad>(control(pw::Param::Trig),
	                                  [&host, id](uint32_t& fires) { return pinwheelGustFires(host, id, fires); });
	hits_ = chip(pw::Param::FeedHits, "Hits");
	notes_ = chip(pw::Param::FeedNotes, "Notes");
	clock_ = chip(pw::Param::FeedClock, "Clock");
	poisson_ = chip(pw::Param::Poisson, "Poisson");
	gust_ = knob(pw::Param::Gust, "Gust");
	breeze_ = knob(pw::Param::Breeze, "Breeze");
	retrig_ = chip(pw::Param::Retrig, "Retrig");
	retrigMode_ = chip(pw::Param::RetrigMode, "Mode"); // a two-way picker: it prints Phase or Restart
	phase_ = knob(pw::Param::Phase, "Phase");
	around_ = std::make_unique<PillStack>(
	    std::array<PillStack::Spec, 2> { PillStack::Spec { &control(pw::Param::Doppler), nullptr, "Doppler" },
	                                     PillStack::Spec { &control(pw::Param::Air), nullptr, "Air" } },
	    "Around");
	seed_ = box(pw::Param::Seed, "Seed");
	rate_ = box(pw::Param::Rate, "Clock");
	hpWet_ = std::make_unique<FaderPill>(control(pw::Param::HpWet), "HP");
	subThru_ = chip(pw::Param::SubThru, "Sub Thru");
	mix_ = knob(pw::Param::Mix, "");
	// THE EFFECTS, in their order: routing chips, Depth, settings.
	static constexpr const char* kRouteNames[] = { "R1", "R2", "R3" };
	for (int e = 0; e < pw::kEffects; ++e) {
		EffectRow& row = effects_[static_cast<size_t>(e)];
		const auto effect = static_cast<pw::Effect>(e);
		const pw::EffectParams& ep = pw::kEffectParams[static_cast<size_t>(e)];
		for (int k = 0; k < pw::kRotors; ++k) {
			row.route[static_cast<size_t>(k)] = chip(pw::effectRoute(effect, k), kRouteNames[k]);
			addChild(row.route[static_cast<size_t>(k)].get());
		}
		row.depth = knob(ep.depth, "Depth");
		addChild(row.depth.get());
		for (const EffectCell& cell : kEffectCells[static_cast<size_t>(e)]) {
			if (cell.pills) {
				std::array<PillStack::Spec, PillStack::kCount> specs {};
				for (size_t i = 0; i < PillStack::kCount; ++i) {
					const auto p = static_cast<pw::Param>(ep.setting[static_cast<size_t>(cell.sets[i])]);
					specs[i] = PillStack::Spec { &control(p), nullptr, pw::kParamDescs[static_cast<size_t>(p)].shortName };
				}
				row.pills = std::make_unique<PillStack>(specs, pw::kEffectNames[e]);
				addChild(row.pills.get());
				continue;
			}
			// A STACKED CELL: more than one setting, or a bare box (its cell a box cell, so its value has the room).
			const bool stacked = cell.count() > 1 || cell.bare != 0u;
			for (size_t place = 0; place < cell.sets.size(); ++place) {
				const int n = cell.sets[place];
				if (n < 0 || ep.setting[static_cast<size_t>(n)] == pw::kNoParam) {
					continue;
				}
				const auto p = static_cast<pw::Param>(ep.setting[static_cast<size_t>(n)]);
				const device::ParamDesc& d = pw::kParamDescs[static_cast<size_t>(p)];
				std::unique_ptr<visage::Frame> w;
				if (offOn(d)) {
					w = chip(p, d.shortName);
				}
				else if (stacked || d.stepped) {
					// A BOX: a stepped choice (the Filter's Type a dropdown, its choices offered by the box's menu), or any
					// setting stacked in a shared cell, compact there.
					auto b = box(p, (cell.bare & (1u << place)) != 0u ? "" : d.shortName);
					b->setCompact(stacked);
					w = std::move(b);
				}
				else {
					auto k = std::make_unique<Knob>(control(p), d.shortName, notifier_);
					k->setFaceDiameter(kSmallKnob);
					w = std::move(k);
				}
				addChild(w.get());
				row.setting[static_cast<size_t>(n)] = std::move(w);
			}
		}
	}
	// THE ROTORS.
	static constexpr const char* kRotorNames[] = { "Rotor 1", "Rotor 2", "Rotor 3" };
	for (int k = 0; k < pw::kRotors; ++k) {
		Group& g = rotors_[static_cast<size_t>(k)];
		const auto f = [&](pw::RField field) { return pw::rotorParam(k, field); };
		g.on = chip(f(pw::RField::On), kRotorNames[k]);
		if (k > 0) {
			g.clutch = knob(f(pw::RField::Clutch), "Clutch");
			g.ratio = box(f(pw::RField::Ratio), "Ratio");
		}
		g.mass = knob(f(pw::RField::Mass), "Mass");
		g.drag = knob(f(pw::RField::Drag), "Drag");
		g.top = box(f(pw::RField::Top), "Top");
		{
			// TOP READS ON THE GRID (1/1 .. 1/32), THEN IN HZ: the device's own text.
			const DeviceControl* adapter = &control(f(pw::RField::Top));
			g.top->setReadoutFormatter([adapter](double at) { return adapter->textAt(at); });
		}
		// TRACK STACKED, CAPTION OVER ITS VALUE, AS TOP IS: a compact row was 40 px for "Track" and "Pitch" side by side
		// (20 + 20 + the caret) and they met. `textFits` is the case that says so.
		g.track = box(f(pw::RField::Track), "Track");
		g.drive = chip(f(pw::RField::Drive), "Drive");
		g.governor = knob(f(pw::RField::Governor), "");
		g.petals = box(f(pw::RField::Petals), "Petals");
		g.width = knob(f(pw::RField::Width), "Width");
		g.edge = knob(f(pw::RField::Edge), "Edge");
		g.spread = std::make_unique<FaderPill>(control(f(pw::RField::Spread)), "Spread");
		g.sym = pinwheelSymCell(host_, device_, k, ctl, kKnobDiameter);
		g.steps = NameChip::attach(*g.governor, control(f(pw::RField::Steps)), "Governor");
		for (visage::Frame* fr : std::initializer_list<visage::Frame*> { g.on.get(), g.clutch.get(), g.ratio.get(), g.mass.get(),
		                                                                 g.drag.get(), g.top.get(), g.track.get(), g.drive.get(),
		                                                                 g.governor.get(), g.petals.get(), g.width.get(),
		                                                                 g.edge.get(), g.sym.get(), g.spread.get() }) {
			if (fr != nullptr) {
				addChild(fr);
			}
		}
	}
	dub_ = NameChip::attach(*mix_, control(pw::Param::Dub), "Mix");
	// THE POST-FX RAIL — over the lane when there is one, a phantom while there is not (`followLane`). COMP's, collapsed to
	// a strip to start, so the window keeps its size until the lane is opened.
	// THE LANE OFFERS PINWHEEL's SIX OUTPUTS to its devices, by their names (`pinwheel_ops.cpp` publishes them inward).
	lane_ = std::make_unique<FxLaneRail>(
	    FxLaneRail::Spec { kLaneLabel, kLaneLine, &laneOf, static_cast<size_t>(pw::Out::kCount), &pinwheelSourceName }, registry,
	    notifier_);
	addChild(lane_.get());
	lane_->onRailWidthChanged([this]() {
		resized();
		redraw();
		minimumSizeChanged();
	});
	{
		void* const held = host.containerSurfaceOf(id);
		(void)followLane(held);
		chainPin_.hold(held);
	}
	(void)lane_->setCollapsed(true);
	for (visage::Frame* fr : std::initializer_list<visage::Frame*> {
	         view_.get(), windFader_.get(), depthFader_.get(), windMeter_.get(), speedMeter_.get(), brake_.get(), brakeTime_.get(),
	         crownOn_.get(), crownRatio_.get(), crownGlide_.get(), crownDepth_.get(), trig_.get(),
	         hits_.get(), notes_.get(), clock_.get(), poisson_.get(), gust_.get(), breeze_.get(), retrig_.get(), retrigMode_.get(), phase_.get(),
	         around_.get(),
	         seed_.get(), rate_.get(), hpWet_.get(), subThru_.get(), mix_.get() }) {
		addChild(fr);
	}
}

PinwheelExpanded::~PinwheelExpanded() = default;

bool PinwheelExpanded::followLane(void* held) {
	bool moved = lane_->follow(held);
	// A PHANTOM EXACTLY WHILE THERE IS NO LANE: its (+) builds one and opens its add menu once its column exists.
	const bool wantPhantom = laneOf(held) == nullptr;
	if (wantPhantom != phantomShown_) {
		phantomShown_ = wantPhantom;
		if (wantPhantom) {
			lane_->setPhantom(kLaneEmpty, [this] {
				if (pw::ensurePostLane(host_.containerSurfaceOf(device_)) != nullptr) {
					pendingAddMenu_ = true;
				}
			});
		}
		else {
			lane_->setPhantom({}, {});
		}
		moved = true;
	}
	return moved;
}

float PinwheelExpanded::railWidth() const {
	return lane_ != nullptr ? lane_->railWidth() : 0.0f;
}

void PinwheelExpanded::setPresentedOn(SurfaceLayers* host) { lane_->setPresentedOn(host); }

void PinwheelExpanded::onInnerNestChanged() { lane_->setNest(innerNest()); }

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
	// EVERY GATED CONTROL THE WINDOW ITSELF SHOWS OR HIDES (the Symmetry cells show their own): Poisson.
	return isLive(pw::Param::Poisson) ? 1 : 0;
}

void PinwheelExpanded::modulationBound(ModState* mod, EditHistory* history) {
	// THE OUTPUTS' CHIPS — NO ARMS WITHOUT A STATE TO ARM AGAINST (SKLITTER's rail's rule): a chip over nothing is a control
	// that cannot do what its arrow says.
	for (size_t n = 0; n < outputArms_.size(); ++n) {
		if (outputArms_[n] != nullptr) {
			removeChild(outputArms_[n].get());
			outputArms_[n].reset();
		}
		if (mod == nullptr) {
			continue;
		}
		const std::string name = pw::kOutputs[n].name;
		outputArms_[n] = std::make_unique<SourceArm>(*mod, backplane::Source::output(device_, n), name);
		dressOutputChip(*outputArms_[n], &pw::kDescriptor, n, name);
		addChild(outputArms_[n].get());
	}
	layOutOutputArms();
	for (Knob* k : { gust_.get(), breeze_.get(), phase_.get(), mix_.get(), brakeTime_.get(),
	                 crownDepth_.get() }) {
		k->setModulation(mod, history);
	}
	for (EffectRow& row : effects_) {
		row.depth->setModulation(mod, history);
		for (const auto& w : row.setting) {
			if (auto* k = dynamic_cast<Knob*>(w.get())) {
				k->setModulation(mod, history);
			}
		}
	}
	for (Group& g : rotors_) {
		for (Knob* k : { g.clutch.get(), g.mass.get(), g.drag.get(), g.governor.get(), g.width.get(), g.edge.get() }) {
			if (k != nullptr) {
				k->setModulation(mod, history);
			}
		}
	}
	for (size_t i = 0; i < static_cast<size_t>(pw::Param::kCount); ++i) {
		control(static_cast<pw::Param>(i)).setModulation(mod, history);
	}
	view_->refreshWatch(); // after the adapters: the picture finds the state through them
	lane_->setOuterModulation(mod, history, [this] { return watchedDevice(); });
}

visage::Point PinwheelExpanded::minimumSize() const {
	const float strip = kLabelHeight + kCellHeight;
	const float h = kPad + kFlower + kRowGap + kGroupHeight + kRowGap + strip + kPad;
	visage::Point p { kPad * 2.0f + kContentWidth + railWidth(), h };
	if (!lane_->collapsed()) {
		p.y = std::max(p.y, lane_->openMinimumHeight());
	}
	return p;
}

visage::Point PinwheelExpanded::maximumSize() const {
	const visage::Point natural = minimumSize();
	// TO 1000 x 600 AT MOST, AS ASKED — wider only while the Post-FX lane is open, by its column.
	return { std::max(natural.x, 1000.0f + (lane_->collapsed() ? 0.0f : railWidth() - FxLaneRail::kCollapsedWidth)),
		     std::max(natural.y, std::min(600.0f, natural.y + 15.0f)) };
}

std::string PinwheelExpanded::title() const {
	return pw::kTraits.name;
}

void PinwheelExpanded::resized() { layOut(); }

void PinwheelExpanded::layOut() {
	laidOutKey_ = stateKey();
	// THE POST-FX RAIL ON THE RIGHT EDGE, full height; the face in what is left.
	const float rail = railWidth();
	lane_->setBounds(visage::Frame::width() - rail, 0.0f, rail, height());
	lane_->setVisible(rail > 0.0f);
	const float left = kPad;
	const float width = std::max(kContentWidth, visage::Frame::width() - rail - 2.0f * kPad);
	const float y0 = kPad;
	const auto boxY = [&](float rowY) { return rowY + (kCellHeight - ValueBox::kHeight) * 0.5f; };

	// THE EFFECTS COLUMN, left, centred down the flower's height: a row each, in their order.
	{
		const float rows = static_cast<float>(pw::kEffects) * kCellHeight + static_cast<float>(pw::kEffects - 1) * kEffectRowGap;
		float y = y0 + 0.5f * (kFlower - rows);
		for (int e = 0; e < pw::kEffects; ++e) {
			EffectRow& row = effects_[static_cast<size_t>(e)];
			effectRows_[static_cast<size_t>(e)] = { left, y, kEffectsWidth, kCellHeight };
			// THE CAPTION ON TOP OF THE LABEL CELL, THE THREE CHIPS UNDER IT.
			const float chipsY = y + kLabelHeight + 0.5f * (kCellHeight - kLabelHeight - SwitchChip::kHeight);
			for (int k = 0; k < pw::kRotors; ++k) {
				row.route[static_cast<size_t>(k)]->setBounds(left + static_cast<float>(k) * (kRouteChip + 2.0f), chipsY, kRouteChip,
				                                              SwitchChip::kHeight);
			}
			float x = left + kEffectLabel;
			row.depth->setBounds(x, y, kCell, kCellHeight);
			x += kCell;
			for (const EffectCell& cell : kEffectCells[static_cast<size_t>(e)]) {
				const int count = cell.count();
				if (count == 0) {
					continue;
				}
				if (cell.pills) {
					row.pills->setBounds(x, y, kPillCell, kCellHeight); // at the row's height: the pills take what the readout leaves
					x += kPillCell;
					continue;
				}
				if (count == 1 && cell.bare == 0u) {
					visage::Frame* w = row.setting[static_cast<size_t>(cell.sets[0])].get();
					if (dynamic_cast<Knob*>(w) != nullptr) {
						w->setBounds(x, y + 0.5f * (kCellHeight - Knob::columnHeight(kSmallKnob)), kSmallCell, Knob::columnHeight(kSmallKnob));
						x += kSmallCell;
					}
					else if (dynamic_cast<SwitchChip*>(w) != nullptr) {
						w->setBounds(x + 2.0f, y + 0.5f * (kCellHeight - SwitchChip::kHeight), kSmallCell - 4.0f, SwitchChip::kHeight);
						x += kSmallCell;
					}
					else {
						w->setBounds(x + 2.0f, boxY(y), kBoxCell - 4.0f, ValueBox::kHeight);
						x += kBoxCell;
					}
					continue;
				}
				// A STACK, centred in the row's height: compact boxes and chips, one over the next.
				float stack = 0.0f;
				for (const int n : cell.sets) {
					if (n >= 0) {
						visage::Frame* w = row.setting[static_cast<size_t>(n)].get();
						stack += (dynamic_cast<SwitchChip*>(w) != nullptr ? SwitchChip::kHeight : ValueBox::kCompactHeight) + 2.0f;
					}
				}
				float sy = y + 0.5f * (kCellHeight - (stack - 2.0f));
				for (const int n : cell.sets) {
					if (n < 0) {
						continue;
					}
					visage::Frame* w = row.setting[static_cast<size_t>(n)].get();
					const float h = dynamic_cast<SwitchChip*>(w) != nullptr ? SwitchChip::kHeight : ValueBox::kCompactHeight;
					w->setBounds(x + 2.0f, sy, kBoxCell - 4.0f, h);
					sy += h + 2.0f;
				}
				x += kBoxCell;
			}
			effectUsed_[static_cast<size_t>(e)] = x - (left + kEffectLabel);
			y += kCellHeight + kEffectRowGap;
		}
	}

	// THE PICTURE ROW, right of the effects: Wind | its meter | the flower | rotor 1's speed | Depth, then the Brake.
	{
		const float rowWidth = 2.0f * (kFaderWidth + kFaderGap + PinwheelMeter::kWidth + kFaderGap) + kFlower + kFaderGap + kBrakeWidth;
		const float from = left + kEffectsWidth + kGroupGap;
		float x = from + 0.5f * (left + width - from - rowWidth);
		windFader_->setBounds(x, y0, kFaderWidth, kFlower);
		x += kFaderWidth + kFaderGap;
		windMeter_->setBounds(x, y0, PinwheelMeter::kWidth, kFlower);
		x += PinwheelMeter::kWidth + kFaderGap;
		view_->setBounds(x, y0, kFlower, kFlower);
		x += kFlower + kFaderGap;
		speedMeter_->setBounds(x, y0, PinwheelMeter::kWidth, kFlower);
		x += PinwheelMeter::kWidth + kFaderGap;
		depthFader_->setBounds(x, y0, kFaderWidth, kFlower);
		x += kFaderWidth + kFaderGap;
		// THE BRAKE, BY THE DEPTH FADER, its Stop (Brake Time) under it; then THE CROWN in violet: caption, On, Ratio, Depth.
		// THE CROWN's ROWS: caption, what it hears (a note and a confidence bar), On, Ratio, Glide, Depth.
		const float heard = kLabelHeight + 4.0f;
		const float crown = kLabelHeight + heard + SwitchChip::kHeight + ValueBox::kHeight + kPillHeight + kCellHeight
		                    + 5.0f * kStackGap + 6.0f;
		const float column = 2.0f * kCellHeight + kStackGap + kRowGap + crown;
		float cy = y0 + 0.5f * (kFlower - column);
		brake_->setBounds(x, cy, kBrakeWidth, kCellHeight);
		cy += kCellHeight + kStackGap;
		brakeTime_->setBounds(x + 0.5f * (kBrakeWidth - kCell), cy, kCell, kCellHeight);
		cy += kCellHeight + kRowGap;
		crownBlock_ = { x - 2.0f, cy - 2.0f, kBrakeWidth + 4.0f, crown + 2.0f };
		cy += kLabelHeight + kStackGap;
		crownReadoutY_ = cy;
		cy += heard + kStackGap;
		crownOn_->setBounds(x + 2.0f, cy, kBrakeWidth - 4.0f, SwitchChip::kHeight);
		cy += SwitchChip::kHeight + kStackGap;
		crownRatio_->setBounds(x + 2.0f, cy, kBrakeWidth - 4.0f, ValueBox::kHeight);
		cy += ValueBox::kHeight + kStackGap;
		crownGlide_->setBounds(x + 2.0f, cy, kBrakeWidth - 4.0f, kPillHeight);
		cy += kPillHeight + kStackGap;
		crownDepth_->setBounds(x + 0.5f * (kBrakeWidth - kCell), cy, kCell, kCellHeight);
	}

	// THE ROTORS' GROUPS, side by side, five cells each. The caption line: On at the left, Drive at the right. Row a its
	// law: Clutch (2, 3), Mass, Drag, Top over Track, Governor·Steps; row b its petals: Ratio (2, 3) over Petals, Width,
	// Edge, Symmetry (two cells).
	const float groupsTop = y0 + kFlower + kRowGap;
	for (int k = 0; k < pw::kRotors; ++k) {
		Group& g = rotors_[static_cast<size_t>(k)];
		const float gx = left + static_cast<float>(k) * (kGroupWidth + kGroupGap);
		groups_[static_cast<size_t>(k)] = { gx - 4.0f, groupsTop - 2.0f, kGroupWidth + 8.0f, kGroupHeight };
		const float captionChipY = groupsTop + 0.5f * (kCaptionHeight - SwitchChip::kHeight);
		g.on->setBounds(gx + 2.0f, captionChipY, 58.0f, SwitchChip::kHeight);
		g.drive->setBounds(gx + kGroupWidth - kCell + 2.0f, captionChipY, kCell - 4.0f, SwitchChip::kHeight);
		// SPREAD ON THE CAPTION LINE, between On and Drive: the line's free room, so the group needs no sixth cell.
		{
			const float from = gx + 2.0f + 58.0f + 6.0f;
			const float to = gx + kGroupWidth - kCell - 4.0f;
			g.spread->setBounds(from, groupsTop, std::max(0.0f, to - from), kCaptionHeight);
		}
		const float a = groupsTop + kCaptionHeight;
		const float b = a + kCellHeight + kStackGap;
		const auto cellX = [&](int c) { return gx + static_cast<float>(c) * kCell; };
		// TWO STACKED BOXES (2 x 28) IN THE 59 px COLUMN, 2 px between, the pair centred: Top over Track, Ratio over Petals.
		constexpr float kPairGap = 2.0f;
		static_assert(2.0f * ValueBox::kHeight + kPairGap <= kCellHeight);
		const auto pairTop = [&](float rowY) { return rowY + 0.5f * (kCellHeight - 2.0f * ValueBox::kHeight - kPairGap); };
		if (g.clutch != nullptr) {
			g.clutch->setBounds(cellX(0), a, kCell, kCellHeight);
			g.ratio->setBounds(cellX(0) + 2.0f, pairTop(b), kCell - 4.0f, ValueBox::kHeight);
			g.petals->setBounds(cellX(0) + 2.0f, pairTop(b) + ValueBox::kHeight + kPairGap, kCell - 4.0f, ValueBox::kHeight);
		}
		else {
			g.petals->setBounds(cellX(0) + 2.0f, boxY(b), kCell - 4.0f, ValueBox::kHeight);
		}
		g.mass->setBounds(cellX(1), a, kCell, kCellHeight);
		g.drag->setBounds(cellX(2), a, kCell, kCellHeight);
		g.top->setBounds(cellX(3) + 2.0f, pairTop(a), kCell - 4.0f, ValueBox::kHeight);
		g.track->setBounds(cellX(3) + 2.0f, pairTop(a) + ValueBox::kHeight + kPairGap, kCell - 4.0f, ValueBox::kHeight);
		g.governor->setBounds(cellX(4), a, kCell, kCellHeight);
		NameChip::place(*g.governor, *g.steps);
		g.width->setBounds(cellX(1), b, kCell, kCellHeight);
		g.edge->setBounds(cellX(2), b, kCell, kCellHeight);
		g.sym->setBounds(cellX(3), b, 2.0f * kCell, kCellHeight);
		(void)g.sym->refresh();
	}

	// THE MASTER STRIP: WIND & FEEDS, AROUND, Seed and the Clock, HP and Sub Thru, and Mix, the one reached for most, last.
	stripY_ = groupsTop + kGroupHeight + 0.5f * kRowGap;
	const float y = groupsTop + kGroupHeight + kRowGap + kLabelHeight;
	const float chipCell = 52.0f;
	trig_->setBounds(left + 0.5f * (kCell - TrigPad::kDiameter), y + 0.5f * (kCellHeight - TrigPad::kDiameter), TrigPad::kDiameter,
	                 TrigPad::kDiameter);
	float x = left + kCell;
	// RETRIG UNDER HITS AND NOTES: three chips in the cell, where a note lands the pattern beside the feeds that bring them.
	{
		const float stackTop = y + 0.5f * (kCellHeight - 3.0f * SwitchChip::kHeight - 2.0f * 2.0f);
		hits_->setBounds(x + 2.0f, stackTop, chipCell - 4.0f, SwitchChip::kHeight);
		notes_->setBounds(x + 2.0f, stackTop + SwitchChip::kHeight + 2.0f, chipCell - 4.0f, SwitchChip::kHeight);
		retrig_->setBounds(x + 2.0f, stackTop + 2.0f * (SwitchChip::kHeight + 2.0f), chipCell - 4.0f, SwitchChip::kHeight);
	}
	x += chipCell;
	// CLOCK AND POISSON OVER RETRIG's MODE: the same three rows, so the Mode sits beside the Retrig it qualifies.
	{
		const float stackTop = y + 0.5f * (kCellHeight - 3.0f * SwitchChip::kHeight - 2.0f * 2.0f);
		clock_->setBounds(x + 2.0f, stackTop, chipCell - 4.0f, SwitchChip::kHeight);
		poisson_->setBounds(x + 2.0f, stackTop + SwitchChip::kHeight + 2.0f, chipCell - 4.0f, SwitchChip::kHeight);
		retrigMode_->setBounds(x + 2.0f, stackTop + 2.0f * (SwitchChip::kHeight + 2.0f), chipCell - 4.0f, SwitchChip::kHeight);
	}
	poisson_->setVisible(isLive(pw::Param::Poisson));
	x += chipCell;
	gust_->setBounds(x, y, kCell, kCellHeight);
	breeze_->setBounds(x + kCell, y, kCell, kCellHeight);
	x += 2.0f * kCell;
	// PHASE: where a retrigger lands.
	phase_->setBounds(x, y, kCell, kCellHeight);
	x += kCell;
	aroundX_ = x + kStripGap;
	around_->setBounds(aroundX_, y, kPillCell, kCellHeight);
	x = aroundX_ + kPillCell + kStripGap;
	{
		const float gap = 2.0f; // two boxes in one knob cell's height
		const float top = y + 0.5f * (kCellHeight - 2.0f * ValueBox::kHeight - gap);
		seed_->setBounds(x, top, 52.0f, ValueBox::kHeight);
		rate_->setBounds(x, top + ValueBox::kHeight + gap, 52.0f, ValueBox::kHeight);
	}
	x += 52.0f + kStripGap;
	{
		const float hpTop = y + 0.5f * (kCellHeight - kPillHeight - kStackGap - SwitchChip::kHeight);
		hpWet_->setBounds(x, hpTop, kStripPair, kPillHeight);
		subThru_->setBounds(x, hpTop + kPillHeight + kStackGap, kStripPair, SwitchChip::kHeight);
	}
	mix_->setBounds(left + width - kCell, y, kCell, kCellHeight);
	NameChip::place(*mix_, *dub_);
	// THE OUTPUTS: the span between HP and Mix, the chips wrapping onto as many rows as the walk asks.
	{
		const float from = x + kStripPair + kStripGap;
		const float to = left + width - kCell - kStripGap;
		outputsBlock_ = { from, y, std::max(0.0f, to - from), kCellHeight };
	}
	layOutOutputArms();
	refreshGreys();
}

void PinwheelExpanded::layOutOutputArms() {
	// THE SIX AS THREE BY TWO, in the house chip's padding, gap and row height (`layoutOutputGrid`'s arithmetic): six to a
	// row in this block left each chip 25 px and cut "Crown" (50 px) to nothing; three to a row gives each about 60. The
	// card keeps its own grid (`Traits::outputGridColumns`, six in one row, where it has the width).
	constexpr size_t kColumns = 3;
	const size_t count = outputArms_.size();
	const size_t rows = (count + kColumns - 1) / kColumns;
	const float h = static_cast<float>(rows) * kCardOutputStripHeight;
	const float top = outputsBlock_.y() + 0.5f * (outputsBlock_.height() - h);
	const float usable = std::max(0.0f, outputsBlock_.width() - 2.0f * kCardOutputChipPadX);
	const float cols = static_cast<float>(kColumns);
	const float cell = std::max(0.0f, (usable - (cols - 1.0f) * kCardOutputChipGap) / cols);
	for (size_t n = 0; n < count; ++n) {
		if (outputArms_[n] == nullptr) {
			continue;
		}
		const size_t row = n / kColumns;
		const size_t col = n % kColumns;
		outputArms_[n]->setBounds(outputsBlock_.x() + kCardOutputChipPadX + static_cast<float>(col) * (cell + kCardOutputChipGap),
		                          top + static_cast<float>(row) * kCardOutputStripHeight + (kCardOutputStripHeight - SourceArm::kHeight) * 0.5f,
		                          cell, SourceArm::kHeight);
	}
}

void PinwheelExpanded::refreshGreys() {
	// GREYED, each because a control on this face would wake it.
	rate_->setEnabled(pinwheelClockHeard(host_, device_));
	// THE CROWN's RATIO AND DEPTH, heard while it is on (its On chip beside them wakes them).
	const bool crown = host_.fieldAt(device_, static_cast<size_t>(pw::Param::CrownOn)) >= 0.5f;
	// WHAT ITS EAR HEARS, from the readings: the pitch as a note and cents, and how clear it is.
	{
		const bool live = host_.readingCountAt(device_) >= static_cast<size_t>(pw::Reading::kCount);
		const float hz = live ? host_.readingAt(device_, static_cast<size_t>(pw::Reading::PitchHz)) : 0.0f;
		const float c = live ? host_.readingAt(device_, static_cast<size_t>(pw::Reading::PitchConfidence)) : 0.0f;
		crownReadout_ = pinwheelNoteNameOf(std::isfinite(hz) ? hz : 0.0);
		crownConfidence_ = std::isfinite(c) ? std::clamp(c, 0.0f, 1.0f) : 0.0f;
	}
	// THE CROWN's RATIO IS HEARD BY THE CROWN AND BY EVERY ROTOR TRACKING PITCH (their Top x the pitch x Ratio): lit while
	// either is; the Depth is the Crown's alone.
	bool tracksPitch = false;
	for (int k = 0; k < pw::kRotors; ++k) {
		tracksPitch = tracksPitch
		              || (pinwheelRotorOn(host_, device_, k)
		                  && std::lround(host_.fieldAt(device_, static_cast<size_t>(pw::rotorParam(k, pw::RField::Track))))
		                         == static_cast<long>(pw::Track::Pitch));
	}
	crownNum_->setEnabled(crown || tracksPitch);
	crownDen_->setEnabled(crown || tracksPitch);
	// THE GLIDE, by the ratio's rule: the pitch it glides is read by the crown and by a rotor tracking Pitch.
	crownGlide_->setActive(crown || tracksPitch);
	crownGlide_->setReadout(control(pw::Param::CrownGlide).text());
	// RETRIG's MODE: what a retrigger resets, so it waits on Retrig (a chip beside it on this face wakes it).
	retrigMode_->setEnabled(host_.fieldAt(device_, static_cast<size_t>(pw::Param::Retrig)) >= 0.5f);
	crownDepth_->setActive(crown);
	const bool filtering = host_.fieldAt(device_, static_cast<size_t>(pw::Param::HpWet)) > static_cast<float>(fx::kWetHighpassLog2Min);
	subThru_->setEnabled(filtering && host_.fieldAt(device_, static_cast<size_t>(pw::Param::Mix)) > 0.0f);
	hpWet_->setReadout(control(pw::Param::HpWet).text());
	// EACH EFFECT's KNOBS, heard only while a rotor routed to it is on.
	for (int e = 0; e < pw::kEffects; ++e) {
		EffectRow& row = effects_[static_cast<size_t>(e)];
		const bool heard = pinwheelEffectHeard(host_, device_, static_cast<pw::Effect>(e));
		row.depth->setActive(heard);
		const bool filter = static_cast<pw::Effect>(e) == pw::Effect::Filter;
		for (size_t n = 0; n < pw::kEffectSettings; ++n) {
			// THE FILTER IS A STATIC FILTER WHILE ITS TYPE IS ON, routed or not: its Type always heard, its settings while it
			// is not Off; only its Depth (what the petals move it by) waits for a routed rotor that is on.
			const bool type = filter && n == pw::set::kType;
			const bool settingHeard = !filter ? heard : (type || pinwheelFilterOn(host_, device_));
			setSettingActive(row.setting[n].get(), settingHeard);
		}
		if (row.pills != nullptr) {
			// THE FILTER's CUTOFF, RESO AND DRIVE: a static filter's, heard whenever its Type is not Off.
			row.pills->setActive(filter ? pinwheelFilterOn(host_, device_) : heard); // with its row, as its knobs are
		}
	}
	// EACH ROTOR: its law (Clutch below 100% for 2 and 3), its Ratio (Clutch above 0), its petals (On), its Steps.
	for (int k = 0; k < pw::kRotors; ++k) {
		Group& g = rotors_[static_cast<size_t>(k)];
		const bool on = pinwheelRotorOn(host_, device_, k);
		const bool law = pinwheelLawHeard(host_, device_, k);
		for (Knob* kn : { g.mass.get(), g.drag.get(), g.governor.get() }) {
			kn->setActive(law);
		}
		g.top->setEnabled(law);
		g.track->setEnabled(law);
		g.drive->setEnabled(law);
		g.steps->setEnabled(pinwheelStepsHeard(host_, device_, k));
		if (g.clutch != nullptr) {
			g.clutch->setActive(on);
			g.ratio->setEnabled(pinwheelRatioHeard(host_, device_, k));
		}
		g.petals->setEnabled(on);
		g.width->setActive(on);
		g.edge->setActive(on);
		g.sym->setEnabled(on);
		g.spread->setActive(on);
		g.spread->setReadout(control(pw::rotorParam(k, pw::RField::Spread)).text());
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
	for (Group& g : rotors_) {
		changed = g.sym->refresh() || changed;
	}
	for (EffectRow& row : effects_) {
		if (row.pills != nullptr) {
			changed = row.pills->refresh() || changed;
		}
	}
	changed = around_->refresh() || changed;
	if (trig_->poll()) {
		changed = true;
	}
	changed = windMeter_->update() || changed;
	changed = speedMeter_->update() || changed;
	if (view_->refresh()) {
		view_->redraw();
		changed = true;
	}
	// THE LANE, RE-ASKED EVERY TICK: the handle is contemporaneous.
	void* const held = host_.containerSurfaceOf(device_);
	changed = followLane(held) || changed;
	changed = lane_->updateCards() > 0 || changed;
	chainPin_.hold(held);
	if (pendingAddMenu_ && lane_->column() != nullptr) {
		pendingAddMenu_ = false;
		lane_->column()->showAddMenu();
		changed = true;
	}
	if (changed) {
		redraw();
	}
	return changed;
}

void PinwheelExpanded::draw(visage::Canvas& canvas) {
	const visage::Font label = font(kKnobLabelSize);
	// EACH EFFECT's CAPTION, dim while nothing it is routed to is on; each routing chip framed in its rotor's colour.
	for (int e = 0; e < pw::kEffects; ++e) {
		const visage::Bounds& b = effectRows_[static_cast<size_t>(e)];
		const bool heard = pinwheelEffectHeard(host_, device_, static_cast<pw::Effect>(e))
		                   || (static_cast<pw::Effect>(e) == pw::Effect::Filter && pinwheelFilterOn(host_, device_));
		canvas.setColor(withAlpha(kMuted, heard ? 1.0f : 0.5f));
		std::string name = pw::kEffectNames[e];
		std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
		canvas.text(name, label, visage::Font::kLeft, b.x(), b.y(), kEffectLabel, kLabelHeight);
		for (int k = 0; k < pw::kRotors; ++k) {
			const SwitchChip& c = *effects_[static_cast<size_t>(e)].route[static_cast<size_t>(k)];
			canvas.setColor(withAlpha(routeHue(k), c.on() ? 0.95f : 0.4f));
			canvas.roundedRectangleBorder(c.x() - 1.0f, c.y() - 1.0f, c.width() + 2.0f, c.height() + 2.0f, 3.0f, 1.0f);
		}
	}
	// EACH ROTOR's GROUP, framed in its colour, its On chip on the caption line framed too.
	for (int k = 0; k < pw::kRotors; ++k) {
		const visage::Bounds& b = groups_[static_cast<size_t>(k)];
		const uint32_t hue = PinwheelView::ringColour(k);
		const bool on = pinwheelRotorOn(host_, device_, k);
		canvas.setColor(withAlpha(hue, on ? 0.6f : 0.25f));
		canvas.roundedRectangleBorder(b.x(), b.y(), b.width(), b.height(), 4.0f, 1.0f);
		const SwitchChip& c = *rotors_[static_cast<size_t>(k)].on;
		canvas.setColor(withAlpha(hue, on ? 0.95f : 0.45f));
		canvas.roundedRectangleBorder(c.x() - 1.0f, c.y() - 1.0f, c.width() + 2.0f, c.height() + 2.0f, 3.0f, 1.0f);
	}
	// THE CROWN's BLOCK, framed and captioned in violet.
	{
		const bool on = host_.fieldAt(device_, static_cast<size_t>(pw::Param::CrownOn)) >= 0.5f;
		const uint32_t hue = PinwheelView::crownColour();
		canvas.setColor(withAlpha(hue, on ? 0.6f : 0.25f));
		canvas.roundedRectangleBorder(crownBlock_.x(), crownBlock_.y(), crownBlock_.width(), crownBlock_.height(), 4.0f, 1.0f);
		canvas.setColor(withAlpha(hue, on ? 1.0f : 0.5f));
		canvas.text("CROWN", label, visage::Font::kLeft, crownBlock_.x() + 4.0f, crownBlock_.y() + 2.0f, crownBlock_.width() - 8.0f,
		            kLabelHeight);
		// WHAT IT HEARS: the note, and a bar as long as the ear is sure.
		canvas.setColor(on ? kValue : kMuted);
		canvas.text(crownReadout_, label, visage::Font::kCenter, crownBlock_.x() + 2.0f, crownReadoutY_, crownBlock_.width() - 4.0f,
		            kLabelHeight);
		const float barW = crownBlock_.width() - 8.0f;
		canvas.setColor(withAlpha(kLine, 0.6f));
		canvas.rectangle(crownBlock_.x() + 4.0f, crownReadoutY_ + kLabelHeight + 1.0f, barW, 2.0f);
		canvas.setColor(withAlpha(hue, on ? 1.0f : 0.4f));
		canvas.rectangle(crownBlock_.x() + 4.0f, crownReadoutY_ + kLabelHeight + 1.0f, barW * crownConfidence_, 2.0f);
	}
	canvas.setColor(withAlpha(kLine, plot::kCoarseAlpha));
	canvas.segment(kPad, stripY_, width() - railWidth() - kPad, stripY_, plot::kLineWidth, true);
	canvas.setColor(kMuted);
	const float capY = stripY_ + 0.5f * kRowGap;
	canvas.text("WIND & FEEDS", label, visage::Font::kLeft, kPad, capY, 5.0f * kCell, kLabelHeight);
	canvas.text("AROUND", label, visage::Font::kLeft, aroundX_, capY, 2.0f * kCell, kLabelHeight);
	canvas.text("OUTPUTS", label, visage::Font::kLeft, outputsBlock_.x(), capY, outputsBlock_.width(), kLabelHeight);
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
	case pw::Param::Retrig: return retrig_.get();
	case pw::Param::RetrigMode: return retrigMode_.get();
	case pw::Param::Phase: return phase_.get();
	case pw::Param::Depth: return depthFader_.get();
	case pw::Param::Brake: return brake_.get();
	case pw::Param::BrakeTime: return brakeTime_.get();
	case pw::Param::CrownOn: return crownOn_.get();
	case pw::Param::CrownNum: return crownNum_.get();
	case pw::Param::CrownDen: return crownDen_.get();
	case pw::Param::CrownDepth: return crownDepth_.get();
	case pw::Param::CrownGlide: return crownGlide_.get();
	case pw::Param::Doppler: return &around_->pill(0);
	case pw::Param::Air: return &around_->pill(1);
	case pw::Param::HpWet: return hpWet_.get();
	case pw::Param::SubThru: return subThru_.get();
	case pw::Param::Mix: return mix_.get();
	case pw::Param::Dub: return dub_.get();
	case pw::Param::Seed: return seed_.get();
	default: break;
	}
	for (int e = 0; e < pw::kEffects; ++e) {
		const EffectRow& row = effects_[static_cast<size_t>(e)];
		const pw::EffectParams& ep = pw::kEffectParams[static_cast<size_t>(e)];
		if (p == ep.depth) return row.depth.get();
		for (size_t n = 0; n < pw::kEffectSettings; ++n) {
			if (static_cast<int>(p) != ep.setting[n]) {
				continue;
			}
			if (row.setting[n] != nullptr) {
				return row.setting[n].get();
			}
			// IN THE THREE-PILL CELL: the pill that drives it.
			for (const EffectCell& cell : kEffectCells[static_cast<size_t>(e)]) {
				for (size_t i = 0; cell.pills && i < PillStack::kCount; ++i) {
					if (cell.sets[i] == static_cast<int>(n)) {
						return &row.pills->pill(i);
					}
				}
			}
		}
		for (int k = 0; k < pw::kRotors; ++k) {
			if (p == pw::effectRoute(static_cast<pw::Effect>(e), k)) return row.route[static_cast<size_t>(k)].get();
		}
	}
	for (int k = 0; k < pw::kRotors; ++k) {
		const Group& g = rotors_[static_cast<size_t>(k)];
		const auto is = [&](pw::RField f) { return pw::rotorParamIndex(k, f) == static_cast<int>(p); };
		if (is(pw::RField::On)) return g.on.get();
		if (is(pw::RField::Clutch)) return g.clutch.get();
		if (is(pw::RField::Ratio)) return g.ratio.get();
		if (is(pw::RField::Mass)) return g.mass.get();
		if (is(pw::RField::Drag)) return g.drag.get();
		if (is(pw::RField::Top)) return g.top.get();
		if (is(pw::RField::Track)) return g.track.get();
		if (is(pw::RField::Drive)) return g.drive.get();
		if (is(pw::RField::Spread)) return g.spread.get();
		if (is(pw::RField::Governor)) return g.governor.get();
		if (is(pw::RField::Steps)) return g.steps.get();
		if (is(pw::RField::Petals)) return g.petals.get();
		if (is(pw::RField::Width)) return g.width.get();
		if (is(pw::RField::Edge)) return g.edge.get();
		if (is(pw::RField::SymZone)) return g.sym.get();
		for (const pw::RField f : { pw::RField::SymWidth, pw::RField::SymEdge, pw::RField::SymPhase, pw::RField::SymAsym,
	                           pw::RField::SymTwist }) {
			if (is(f)) return g.sym->boxFor(static_cast<size_t>(p));
		}
	}
	return nullptr;
}

} // namespace feathers::ui
