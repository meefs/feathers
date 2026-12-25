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


#include "plugin/ui/pinwheel_view.h"

#include "plugin/ui/celestial.h" // reducedMotionRequested
#include "plugin/ui/mod_route_menu.h"
#include "plugin/ui/theme.h"
#include "plugin/ui/value_announce.h"

#include <algorithm>
#include <cmath>

namespace feathers::ui {

namespace pw = fx::pinwheel;

namespace {

constexpr float kTwoPi = 6.2831853f;
/// THE GAUGE's SHARE OF THE FLOWER's RADIUS, and the gap between the rings.
constexpr float kGaugeShare = 0.30f;
constexpr float kRingGap = 3.0f;

} // namespace

uint32_t PinwheelView::ringColour(int ring) {
	constexpr std::array<uint32_t, pw::kSpinners> kHues { tokens::kSpin1, tokens::kSpin2, tokens::kSpin3 };
	return kHues[static_cast<size_t>(std::clamp(ring, 0, pw::kSpinners - 1))];
}

PinwheelView::PinwheelView(const backplane::DeviceHost& host, DeviceInstanceId device,
                           std::array<device::Modulatable*, pw::kSpinners> widths)
    : host_(host), device_(device), widths_(widths) {
	// EACH RING's HANDLE IS A ONE-AXIS `ModHandle` along y, at the ring's top: up (outward) is wider.
	for (int k = 0; k < pw::kSpinners; ++k) {
		mods_[static_cast<size_t>(k)] = ModHandle(
		    { ModHandleAxis { widths_[static_cast<size_t>(k)], false, [this, k](double v) { return centre().y - handleRadius(k, v); } } });
	}
	reducedMotion_ = reducedMotionRequested();

	onMouseDown() = [this](const visage::MouseEvent& e) {
		const int which = handleAt(e.position);
		if (which < 0) {
			return;
		}
		device::Modulatable& width = *widths_[static_cast<size_t>(which)];
		if (e.repeatClickCount() >= 2) {
			(void)width.resetToDefault();
			redraw();
			return;
		}
		ModHandle& mod = mods_[static_cast<size_t>(which)];
		if (e.shouldTriggerPopup() && mod.showMenu(*this)) {
			return;
		}
		dragging_ = which;
		gestureOpen_ = false;
		const visage::Point at = handleCentre(which);
		if (const size_t axis = mod.routeAxisFor(e.isAltDown(), e.position, at.x, at.y); axis != ModHandle::npos) {
			mod.beginRoute(axis, e);
		}
		redraw();
	};
	onMouseDrag() = [this](const visage::MouseEvent& e) {
		if (dragging_ < 0) {
			return;
		}
		ModHandle& mod = mods_[static_cast<size_t>(dragging_)];
		device::Modulatable& width = *widths_[static_cast<size_t>(dragging_)];
		if (mod.routing()) {
			mod.dragRoute(e);
		}
		else {
			if (!gestureOpen_) {
				width.beginGesture();
				gestureOpen_ = true;
			}
			// RADIALLY: the pointer's distance from the centre, wherever round the ring it is.
			const visage::Point c = centre();
			const float r = std::hypot(e.position.x - c.x, e.position.y - c.y);
			width.setValue(widthAtRadius(dragging_, r));
		}
		redraw();
	};
	onMouseUp() = [this](const visage::MouseEvent&) {
		if (dragging_ < 0) {
			return;
		}
		ModHandle& mod = mods_[static_cast<size_t>(dragging_)];
		if (mod.endRoute()) {
			// the route gesture is closed
		}
		else if (gestureOpen_) {
			widths_[static_cast<size_t>(dragging_)]->endGesture();
			announceControl(*this, *widths_[static_cast<size_t>(dragging_)]);
		}
		gestureOpen_ = false;
		dragging_ = -1;
		redraw();
	};
	const auto hover = [this](const visage::MouseEvent& e) {
		const int over = handleAt(e.position);
		if (over != hovering_) {
			hovering_ = over;
			redraw();
		}
	};
	onMouseEnter() = hover;
	onMouseMove() = hover;
	onMouseExit() = [this](const visage::MouseEvent&) {
		hovering_ = -1;
		redraw();
	};
	installTooltipHover(*this, *this);
}

float PinwheelView::fieldOf(pw::Param p) const {
	return host_.fieldAt(device_, static_cast<size_t>(p));
}

//--------------------------------------------------------------------------------------------------//
// GEOMETRY.                                                                                          //
//--------------------------------------------------------------------------------------------------//

visage::Point PinwheelView::centre() const {
	return { 0.5f * width(), 0.5f * height() };
}

float PinwheelView::radius() const {
	return std::max(8.0f, 0.5f * std::min(width(), height()) - kHandleRadius - 2.0f);
}

float PinwheelView::gaugeRadius() const {
	return kGaugeShare * radius();
}

float PinwheelView::ringInner(int ring) const {
	const float g = gaugeRadius() + kRingGap;
	const float band = (radius() - g) / static_cast<float>(pw::kSpinners);
	return g + band * static_cast<float>(ring);
}

float PinwheelView::ringOuter(int ring) const {
	return ringInner(ring + 1) - kRingGap;
}

float PinwheelView::handleRadius(int ring, double width) const {
	const float a = ringInner(ring);
	return a + static_cast<float>(std::clamp(width, 0.0, 1.0)) * (ringOuter(ring) - a);
}

double PinwheelView::widthAtRadius(int ring, float r) const {
	const float a = ringInner(ring);
	return std::clamp(static_cast<double>((r - a) / std::max(1.0f, ringOuter(ring) - a)), 0.0, 1.0);
}

visage::Point PinwheelView::handleCentre(int ring) const {
	const visage::Point c = centre();
	return { c.x, c.y - handleRadius(ring, widths_[static_cast<size_t>(ring)]->value()) };
}

int PinwheelView::handleAt(visage::Point p) const {
	std::array<visage::Point, pw::kSpinners> centres {};
	for (int k = 0; k < pw::kSpinners; ++k) {
		centres[static_cast<size_t>(k)] = handleCentre(k);
	}
	const size_t i = ModHandle::nearest(centres, p, kHandleRadius);
	return i == ModHandle::npos ? -1 : static_cast<int>(i);
}

double PinwheelView::gaugeU(double speed) {
	const double lo = std::exp2(-static_cast<double>(kGaugeOctaves));
	const double span = std::log2(static_cast<double>(kGaugeTop) / lo);
	return speed <= lo ? 0.0 : std::clamp(std::log2(speed / lo) / span, 0.0, 1.0);
}

float PinwheelView::gaugeAngle(double speed) {
	return kGaugeStart + static_cast<float>(gaugeU(speed)) * kGaugeSweep;
}

float PinwheelView::petalAngle(int ring, int petal) const {
	const Ring& r = model_.rings[static_cast<size_t>(ring)];
	const float turn = reducedMotion_ ? 0.0f : r.angle;
	return kTwoPi * (turn + static_cast<float>(petal) / static_cast<float>(std::max(1, r.petals))) - 0.5f * kTwoPi * 0.5f;
}

float PinwheelView::ringFill(int ring) const {
	const Ring& r = model_.rings[static_cast<size_t>(ring)];
	if (!r.on) {
		return 0.0f;
	}
	const double u = (std::log2(std::max(1.0e-6, r.mass)) - pw::kMassLog2Min) / (pw::kMassLog2Max - pw::kMassLog2Min);
	return kMaxFill * static_cast<float>(std::clamp(u, 0.0, 1.0));
}

float PinwheelView::outlineRadius(int ring, float x) const {
	const Ring& r = model_.rings[static_cast<size_t>(ring)];
	const float a = ringInner(ring);
	const double u = 1.0 - std::fabs(std::clamp(static_cast<double>(x), -1.0, 1.0));
	return a + static_cast<float>(pw::petalOutlineOf(u, r.edge)) * (ringOuter(ring) - a);
}

float PinwheelView::ringBrightness(int ring) const {
	const Ring& r = model_.rings[static_cast<size_t>(ring)];
	return r.on ? 0.35f + 0.65f * std::clamp(r.shape, 0.0f, 1.0f) : 0.0f;
}

double PinwheelView::rungSpeed(int r) const {
	if (!laddered() || r < 0 || r >= static_cast<int>(pw::kStepBeats.size())) {
		return -1.0;
	}
	const bool triplet = fieldOf(pw::Param::Triplet) >= 0.5f;
	const double hz = 1.0 / (pw::stepBeatsOf(r, triplet) * static_cast<double>(model_.secondsPerBeat));
	if (hz > static_cast<double>(model_.topHz) * (1.0 + 1.0e-6)) {
		return -1.0;
	}
	return hz / static_cast<double>(model_.topHz);
}

//--------------------------------------------------------------------------------------------------//
// THE READINGS.                                                                                      //
//--------------------------------------------------------------------------------------------------//

void PinwheelView::refreshWatch() {
	ModState* state = routingStateOf(*widths_[0]);
	if (state == watched_) {
		return;
	}
	watched_ = state;
	watch_ = state != nullptr ? state->watch(this) : Watch {};
}

bool PinwheelView::refresh() {
	refreshWatch();
	const Model was = model_;
	// THE RINGS' SETTINGS come from the device's fields (on, rotor, petals, width) whatever the engine says.
	for (int k = 0; k < pw::kSpinners; ++k) {
		Ring& r = model_.rings[static_cast<size_t>(k)];
		r.on = fieldOf(pw::spinnerParam(k, pw::Field::On)) >= 0.5f;
		r.free = static_cast<int>(std::lround(fieldOf(pw::spinnerParam(k, pw::Field::Rotor)))) == static_cast<int>(pw::Rotor::Free);
		r.petals = std::clamp(static_cast<int>(std::lround(fieldOf(pw::spinnerParam(k, pw::Field::Petals)))), pw::kPetalsMin, pw::kPetalsMax);
		r.width = pw::petalWidthOf(fieldOf(pw::spinnerParam(k, pw::Field::Width)));
		r.edge = fieldOf(pw::spinnerParam(k, pw::Field::Edge));
		// ITS ROTOR's MASS: the spin's, or a Free ring's own (the spin's shifted by its offset).
		const double spin = pw::massOf(fieldOf(pw::Param::Mass));
		r.mass = r.free ? spin * pw::offsetScaleOf(fieldOf(pw::spinnerParam(k, pw::Field::MassOff))) : spin;
	}
	const size_t count = host_.readingCountAt(device_);
	if (count < static_cast<size_t>(pw::Reading::kCount)) {
		model_.live = false;
	}
	else {
		const auto reading = [&](size_t i) {
			const float v = host_.readingAt(device_, i);
			return std::isfinite(v) ? v : 0.0f;
		};
		model_.live = true;
		model_.speed = std::clamp(reading(static_cast<size_t>(pw::Reading::Speed)), 0.0f, static_cast<float>(pw::kMaxSpeed));
		model_.target = std::clamp(reading(static_cast<size_t>(pw::Reading::Target)), -1.0f, 64.0f);
		model_.rung = static_cast<int>(std::lround(std::clamp(reading(static_cast<size_t>(pw::Reading::Rung)), -1.0f, 5.0f)));
		model_.topHz = std::max(1.0e-3f, reading(static_cast<size_t>(pw::Reading::TopHz)));
		model_.secondsPerBeat = std::max(1.0e-3f, reading(static_cast<size_t>(pw::Reading::SecondsPerBeat)));
		for (int k = 0; k < pw::kSpinners; ++k) {
			Ring& r = model_.rings[static_cast<size_t>(k)];
			r.angle = std::clamp(reading(pw::spinnerReading(k, pw::SpinnerReading::Angle)), 0.0f, 1.0f);
			r.shape = std::clamp(reading(pw::spinnerReading(k, pw::SpinnerReading::Shape)), 0.0f, 1.0f);
			r.speed = std::clamp(reading(pw::spinnerReading(k, pw::SpinnerReading::Speed)), 0.0f, static_cast<float>(pw::kMaxSpeed));
		}
	}
	const auto same = [](const Model& a, const Model& b) {
		if (a.live != b.live || a.speed != b.speed || a.target != b.target || a.rung != b.rung || a.topHz != b.topHz
		    || a.secondsPerBeat != b.secondsPerBeat) {
			return false;
		}
		for (size_t k = 0; k < a.rings.size(); ++k) {
			const Ring& x = a.rings[k];
			const Ring& y = b.rings[k];
			if (x.on != y.on || x.free != y.free || x.angle != y.angle || x.shape != y.shape || x.speed != y.speed
			    || x.petals != y.petals || x.width != y.width || x.edge != y.edge || x.mass != y.mass) {
				return false;
			}
		}
		return true;
	};
	return !same(was, model_);
}

void PinwheelView::offeredControls(std::vector<Offered>& out) const {
	for (device::Modulatable* w : widths_) {
		out.push_back({ w, Road::Gesture });
	}
}

const char* PinwheelView::tooltipAt(visage::Point local) const {
	switch (handleAt(local)) {
	case 0: return "Spinner 1's Width: how much of each petal's share it covers — drag its ring's handle outward for wider";
	case 1: return "Spinner 2's Width: how much of each petal's share it covers — drag its ring's handle outward for wider";
	case 2: return "Spinner 3's Width: how much of each petal's share it covers — drag its ring's handle outward for wider";
	default:
		return "The pinwheel: a ring of petals per spinner, each turning at its own rotor's speed and brighter while it acts. "
		       "The centre is the main rotor's speed against Top, with the Governor's target and the Steps ladder. Drag a "
		       "ring's handle for its Width";
	}
}

//--------------------------------------------------------------------------------------------------//
// THE DRAWING.                                                                                       //
//--------------------------------------------------------------------------------------------------//

void PinwheelView::drawRing(visage::Canvas& canvas, int k) const {
	const Ring& r = model_.rings[static_cast<size_t>(k)];
	const visage::Point c = centre();
	const float a = ringInner(k);
	const float b = ringOuter(k);
	const uint32_t hue = ringColour(k);
	if (!r.on) {
		// OFF: a faint dotted circle at the ring's middle.
		const float mid = 0.5f * (a + b);
		canvas.setColor(withAlpha(hue, 0.25f));
		for (int i = 0; i < 48; i += 2) {
			const float t0 = kTwoPi * static_cast<float>(i) / 48.0f;
			const float t1 = kTwoPi * static_cast<float>(i + 1) / 48.0f;
			canvas.segment(c.x + mid * std::cos(t0), c.y + mid * std::sin(t0), c.x + mid * std::cos(t1), c.y + mid * std::sin(t1),
			               1.0f, true);
		}
		return;
	}
	// THE PETALS: each drawn by its outline (`outlineRadius`, the curve that cuts the sound) across its share of the
	// ring at Width, filled the more solidly the heavier its rotor, and outlined brighter while it acts.
	const float half = 0.5f * static_cast<float>(r.width) * kTwoPi / static_cast<float>(r.petals);
	const float fill = ringFill(k);
	const auto at = [&](float rad, float ang) { return visage::Point { c.x + rad * std::cos(ang), c.y + rad * std::sin(ang) }; };
	for (int j = 0; j < r.petals; ++j) {
		const float t = petalAngle(k, j);
		std::array<visage::Point, 2 * kOutlineSteps + 1> pts {};
		for (int i = 0; i <= 2 * kOutlineSteps; ++i) {
			const float x = -1.0f + static_cast<float>(i) / static_cast<float>(kOutlineSteps);
			pts[static_cast<size_t>(i)] = at(outlineRadius(k, x), t + x * half);
		}
		if (fill > 0.0f) {
			canvas.setColor(withAlpha(hue, fill));
			const visage::Point base = at(a, t);
			for (size_t i = 0; i + 1 < pts.size(); ++i) {
				canvas.triangle(base.x, base.y, pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y);
			}
		}
		canvas.setColor(withAlpha(hue, ringBrightness(k)));
		for (size_t i = 0; i + 1 < pts.size(); ++i) {
			canvas.segment(pts[i].x, pts[i].y, pts[i + 1].x, pts[i + 1].y, 1.2f, true);
		}
	}
	// A FREE RING's OWN SPEED: a tick on its rim, on the gauge's scale.
	if (r.free) {
		const float ang = gaugeAngle(r.speed);
		canvas.setColor(withAlpha(hue, 0.9f));
		canvas.segment(c.x + (b - 3.0f) * std::cos(ang), c.y + (b - 3.0f) * std::sin(ang), c.x + (b + 3.0f) * std::cos(ang),
		               c.y + (b + 3.0f) * std::sin(ang), 1.5f, true);
	}
}

void PinwheelView::drawGauge(visage::Canvas& canvas) const {
	const visage::Point c = centre();
	const float g = gaugeRadius();
	const auto point = [&](float rad, float ang) { return visage::Point { c.x + rad * std::cos(ang), c.y + rad * std::sin(ang) }; };
	// THE ARC.
	canvas.setColor(withAlpha(kLine, 0.9f));
	constexpr int kSteps = 36;
	for (int i = 0; i < kSteps; ++i) {
		const visage::Point p = point(g, kGaugeStart + kGaugeSweep * static_cast<float>(i) / kSteps);
		const visage::Point q = point(g, kGaugeStart + kGaugeSweep * static_cast<float>(i + 1) / kSteps);
		canvas.segment(p.x, p.y, q.x, q.y, 1.0f, true);
	}
	// TOP.
	{
		const float ang = gaugeAngle(1.0);
		const visage::Point p = point(g - 4.0f, ang);
		const visage::Point q = point(g + 3.0f, ang);
		canvas.setColor(kMuted);
		canvas.segment(p.x, p.y, q.x, q.y, 1.0f, true);
	}
	// THE LADDER, with Steps: a tick a rung, the held one lit.
	if (laddered()) {
		for (int r = 0; r < static_cast<int>(pw::kStepBeats.size()); ++r) {
			const double s = rungSpeed(r);
			if (s < 0.0) {
				continue;
			}
			const float ang = gaugeAngle(s);
			const bool held = r == model_.rung;
			const visage::Point p = point(g - (held ? 6.0f : 3.0f), ang);
			const visage::Point q = point(g, ang);
			canvas.setColor(held ? kAccent : withAlpha(kMuted, 0.8f));
			canvas.segment(p.x, p.y, q.x, q.y, held ? 1.5f : 1.0f, true);
		}
	}
	// THE GOVERNOR's TARGET: a diamond on the arc.
	if (model_.live && model_.target >= 0.0f) {
		const visage::Point p = point(g, gaugeAngle(model_.target));
		canvas.setColor(kAccent);
		canvas.segment(p.x, p.y - 3.0f, p.x + 3.0f, p.y, 1.0f, true);
		canvas.segment(p.x + 3.0f, p.y, p.x, p.y + 3.0f, 1.0f, true);
		canvas.segment(p.x, p.y + 3.0f, p.x - 3.0f, p.y, 1.0f, true);
		canvas.segment(p.x - 3.0f, p.y, p.x, p.y - 3.0f, 1.0f, true);
	}
	// THE NEEDLE: the main rotor's speed.
	if (model_.live) {
		const visage::Point tip = point(g - 2.0f, gaugeAngle(model_.speed));
		canvas.setColor(kValue);
		canvas.segment(c.x, c.y, tip.x, tip.y, 1.5f, true);
		canvas.circle(c.x - 2.0f, c.y - 2.0f, 4.0f);
	}
}

void PinwheelView::draw(visage::Canvas& canvas) {
	if (width() <= 0.0f || height() <= 0.0f) {
		return;
	}
	for (int k = 0; k < pw::kSpinners; ++k) {
		drawRing(canvas, k);
	}
	drawGauge(canvas);
	// THE HANDLES, last: modulation under and over each, as every plot handle draws it.
	for (int k = 0; k < pw::kSpinners; ++k) {
		const visage::Point at = handleCentre(k);
		ModHandle& mod = mods_[static_cast<size_t>(k)];
		mod.drawUnder(canvas, at.x, at.y, kHandleRadius);
		canvas.setColor(withAlpha(ringColour(k), model_.rings[static_cast<size_t>(k)].on ? 1.0f : 0.45f));
		canvas.circle(at.x - kHandleRadius, at.y - kHandleRadius, 2.0f * kHandleRadius);
		mod.drawOver(canvas, at.x, at.y, kHandleRadius);
	}
}

} // namespace feathers::ui
