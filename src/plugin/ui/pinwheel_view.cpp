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
#include <embedded/feathers_fonts.h>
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
	constexpr std::array<uint32_t, pw::kRotors> kHues { tokens::kSpin1, tokens::kSpin2, tokens::kSpin3 };
	return kHues[static_cast<size_t>(std::clamp(ring, 0, pw::kRotors - 1))];
}

uint32_t PinwheelView::rightEarColour(int ring) {
	// RGB TO HSV, THE HUE TURNED, BACK: the alpha kept.
	const uint32_t c = ringColour(ring);
	const float r = static_cast<float>((c >> 16) & 0xffu) / 255.0f;
	const float g = static_cast<float>((c >> 8) & 0xffu) / 255.0f;
	const float b = static_cast<float>(c & 0xffu) / 255.0f;
	const float hi = std::max({ r, g, b });
	const float lo = std::min({ r, g, b });
	const float chroma = hi - lo;
	float h = 0.0f;
	if (chroma > 0.0f) {
		h = hi == r ? std::fmod((g - b) / chroma, 6.0f) : hi == g ? (b - r) / chroma + 2.0f : (r - g) / chroma + 4.0f;
		h *= 60.0f;
	}
	h = std::fmod(h + kRightEarHueShift + 360.0f, 360.0f);
	const float x = chroma * (1.0f - std::fabs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
	const int sector = static_cast<int>(h / 60.0f) % 6;
	float r1 = 0.0f, g1 = 0.0f, b1 = 0.0f;
	switch (sector) {
	case 0: r1 = chroma; g1 = x; break;
	case 1: r1 = x; g1 = chroma; break;
	case 2: g1 = chroma; b1 = x; break;
	case 3: g1 = x; b1 = chroma; break;
	case 4: r1 = x; b1 = chroma; break;
	default: r1 = chroma; b1 = x; break;
	}
	const auto byte = [&](float v) { return static_cast<uint32_t>(std::lround(std::clamp(v + lo, 0.0f, 1.0f) * 255.0f)); };
	return (c & 0xff000000u) | (byte(r1) << 16) | (byte(g1) << 8) | byte(b1);
}

uint32_t PinwheelView::petalInk(int ring) const {
	return withAlpha(ringColour(ring), ringBrightness(ring));
}

uint32_t PinwheelView::rightEarInk(int ring) const {
	return withAlpha(rightEarColour(ring), ringBrightness(ring));
}

PinwheelView::PinwheelView(const backplane::DeviceHost& host, DeviceInstanceId device,
                           std::array<device::Modulatable*, pw::kRotors> widths)
    : host_(host), device_(device), widths_(widths) {
	// EACH RING's HANDLE IS A ONE-AXIS `ModHandle` along y, at the ring's top: up (outward) is wider.
	for (int k = 0; k < pw::kRotors; ++k) {
		mods_[static_cast<size_t>(k)] = ModHandle(
		    { ModHandleAxis { widths_[static_cast<size_t>(k)], false, [this, k](double v) { return centre().y - handleRadius(k, v); } } });
	}
	reducedMotion_ = reducedMotionRequested();

	onMouseDown() = [this](const visage::MouseEvent& e) {
		const int which = handleAt(e.position);
		if (which < 0) {
			if (const int ring = ringAt(e.position); ring >= 0 && onRingPressed_) {
				onRingPressed_(ring);
			}
			return;
		}
		// A PRESS ON A RING's WIDTH HANDLE SHOWS ITS ROTOR's TAB TOO (the card's), at the press, and still drags its width.
		if (onRingPressed_) {
			onRingPressed_(which);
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

float PinwheelView::crownBand() const {
	return std::max(kCrownBandMin, kCrownBandShare * radius());
}

float PinwheelView::ringInner(int ring) const {
	// THE RINGS START PAST THE GAUGE AND THE CROWN's BAND, so the fringe has room of its own at every size.
	const float g = gaugeRadius() + kRingGap + crownBand();
	const float band = (radius() - g) / static_cast<float>(pw::kRotors);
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

bool PinwheelView::rightEarDrawn(int ring) const {
	const Ring& r = model_.rings[static_cast<size_t>(std::clamp(ring, 0, pw::kRotors - 1))];
	return r.on && r.spread > 0.0f;
}

float PinwheelView::rightEarAngle(int ring, int petal) const {
	const Ring& r = model_.rings[static_cast<size_t>(std::clamp(ring, 0, pw::kRotors - 1))];
	return petalAngle(ring, petal) - kTwoPi * r.spread / static_cast<float>(std::max(1, r.petals));
}

int PinwheelView::ringAt(visage::Point p) const {
	const visage::Point c0 = centre();
	const float r = std::hypot(p.x - c0.x, p.y - c0.y);
	for (int k = 0; k < fx::pinwheel::kRotors; ++k) {
		if (r >= ringInner(k) && r <= ringOuter(k)) {
			return k;
		}
	}
	return -1;
}

int PinwheelView::handleAt(visage::Point p) const {
	std::array<visage::Point, pw::kRotors> centres {};
	for (int k = 0; k < pw::kRotors; ++k) {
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
	const int j = std::clamp(petal, 0, pw::kPetalsMax - 1);
	return kTwoPi * (turn + static_cast<float>(r.petal[static_cast<size_t>(j)].centre)) - 0.25f * kTwoPi;
}

float PinwheelView::outlineSampleX(int i) {
	// DENSER TOWARD THE CORNERS (cubic), so a square's near-vertical sides are drawn as sides, not slopes.
	const float a = static_cast<float>(i) / static_cast<float>(kOutlineSteps) - 1.0f; // -1 .. 1
	return a < 0.0f ? -(1.0f - (1.0f + a) * (1.0f + a) * (1.0f + a)) : 1.0f - (1.0f - a) * (1.0f - a) * (1.0f - a);
}

float PinwheelView::strokeOf(int ring) const {
	const Ring& r = model_.rings[static_cast<size_t>(ring)];
	const double u = (std::log2(std::max(1.0e-6, r.mass)) - pw::kMassLog2Min) / (pw::kMassLog2Max - pw::kMassLog2Min);
	return kMinStroke + (kMaxStroke - kMinStroke) * static_cast<float>(std::clamp(u, 0.0, 1.0));
}

float PinwheelView::strokeWidthAt(int ring, float x) const {
	const float a = std::fabs(std::clamp(x, -1.0f, 1.0f));
	return kMinStroke + (strokeOf(ring) - kMinStroke) * std::sin(0.5f * kTwoPi * a);
}

float PinwheelView::outlineRadius(int ring, int petal, float x) const {
	const Ring& r = model_.rings[static_cast<size_t>(ring)];
	const float a = ringInner(ring);
	const pw::Petal& p = r.petal[static_cast<size_t>(std::clamp(petal, 0, pw::kPetalsMax - 1))];
	// ACROSS THE PETAL as the sound reads it (`skewedAcrossOf`): x = -1 the side the reader meets first.
	const double u = pw::skewedAcrossOf(static_cast<double>(x), p.skew);
	const float edge = p.edge;
	return a + static_cast<float>(pw::petalOutlineOf(u, edge)) * (ringOuter(ring) - a);
}

float PinwheelView::ringBrightness(int ring) const {
	const Ring& r = model_.rings[static_cast<size_t>(ring)];
	return r.on ? 0.35f + 0.65f * std::clamp(r.shape, 0.0f, 1.0f) : 0.0f;
}

uint32_t PinwheelView::crownColour() {
	return tokens::kSpinCrown;
}

const std::array<const char*, PinwheelView::kCrownLetters>& PinwheelView::crownLetters() {
	// THE CLASSICAL FIFTY, in their order: sixteen vowels (with अं and अः, a vowel and its mark), then thirty-four
	// consonants (क to ह, and ळ).
	static constexpr std::array<const char*, kCrownLetters> kLetters {
		"अ", "आ", "इ", "ई", "उ", "ऊ", "ऋ", "ॠ", "ऌ", "ॡ", "ए", "ऐ",
		"ओ", "औ", "अं", "अः",
		"क", "ख", "ग", "घ", "ङ", "च", "छ", "ज", "झ", "ञ", "ट", "ठ",
		"ड", "ढ", "ण", "त", "थ", "द", "ध", "न", "प", "फ", "ब", "भ",
		"म", "य", "र", "ल", "व", "श", "ष", "स", "ह", "ळ",
	};
	return kLetters;
}

std::span<const unsigned char> PinwheelView::crownFontForTest() {
	const auto& f = resources::fonts::NotoSansDevanagari_Pinwheel_ttf;
	return { f.data, static_cast<size_t>(f.size) };
}

bool PinwheelView::lettersDrawn() const {
	return model_.crown.on && model_.crown.confidence > 0.0f;
}

int PinwheelView::glowLetter() const {
	if (!(model_.crown.hz > 0.0f)) {
		return -1;
	}
	// THE PITCH CLASS's PLACE ROUND THE RING: C at the top, a semitone a twelfth of the way round, cents and all.
	const double midi = 69.0 + 12.0 * std::log2(static_cast<double>(model_.crown.hz) / 440.0);
	const double pc = midi - 12.0 * std::floor(midi / 12.0);
	return static_cast<int>(std::lround(pc / 12.0 * kCrownLetters)) % kCrownLetters;
}

float PinwheelView::letterAlpha(int i) const {
	if (!lettersDrawn()) {
		return 0.0f;
	}
	const float c = std::clamp(model_.crown.confidence, 0.0f, 1.0f);
	return c * (kLetterAlpha + (i == glowLetter() ? kGlowAlpha : 0.0f));
}

float PinwheelView::letterSize() const {
	// AS LARGE AS FIFTY FIT ROUND THE EDGE, within reason.
	return std::clamp(0.75f * kTwoPi * 0.9f * radius() / static_cast<float>(kCrownLetters), 5.0f, 14.0f);
}

float PinwheelView::letterRingRadius() const {
	return radius() - 0.6f * letterSize();
}

visage::Point PinwheelView::letterCentre(int i) const {
	const visage::Point c = centre();
	const float t = -0.25f * kTwoPi + kTwoPi * static_cast<float>(i) / static_cast<float>(kCrownLetters);
	const float r = letterRingRadius();
	return { c.x + r * std::cos(t), c.y + r * std::sin(t) };
}

void PinwheelView::drawLetters(visage::Canvas& canvas) {
	if (!lettersDrawn()) {
		return;
	}
	const float size = letterSize();
	if (letterFont_ == nullptr || letterFontSize_ != size) {
		letterFont_ = std::make_unique<visage::Font>(size, resources::fonts::NotoSansDevanagari_Pinwheel_ttf, 1.0f);
		letterFontSize_ = size;
	}
	const auto& letters = crownLetters();
	for (int i = 0; i < kCrownLetters; ++i) {
		const visage::Point p = letterCentre(i);
		canvas.setColor(withAlpha(crownColour(), letterAlpha(i)));
		canvas.text(letters[static_cast<size_t>(i)], *letterFont_, visage::Font::kCenter, p.x - size, p.y - size, 2.0f * size,
		            2.0f * size);
	}
}

bool PinwheelView::crownDrawn() const {
	return model_.crown.on;
}

int PinwheelView::crownPetals() const {
	if (model_.crown.hz <= 0.0f) {
		return kCrownPetalsMin;
	}
	const int n = static_cast<int>(std::lround(model_.crown.hz / kCrownHzPerPetal));
	return std::clamp(n, kCrownPetalsMin, kCrownPetalsMax);
}

float PinwheelView::crownBrightness() const {
	if (!crownDrawn()) {
		return 0.0f;
	}
	return kCrownMinBrightness + (1.0f - kCrownMinBrightness) * std::clamp(model_.crown.confidence, 0.0f, 1.0f);
}

float PinwheelView::crownInner() const {
	return gaugeRadius() + 0.5f * kRingGap;
}

float PinwheelView::crownOuter() const {
	return ringInner(0) - 0.5f * kRingGap;
}

void PinwheelView::drawCrown(visage::Canvas& canvas) const {
	// A FINE VIOLET FRINGE round the gauge: many thin petals, turning with the crown, brighter the clearer the pitch.
	if (!crownDrawn()) {
		return;
	}
	const visage::Point c = centre();
	const int n = crownPetals();
	const float a = crownInner();
	const float b = crownOuter();
	const float turn = reducedMotion_ ? 0.0f : model_.crown.angle / static_cast<float>(n);
	canvas.setColor(withAlpha(crownColour(), crownBrightness()));
	for (int j = 0; j < n; ++j) {
		const float t = kTwoPi * (turn + static_cast<float>(j) / static_cast<float>(n));
		canvas.segment(c.x + a * std::cos(t), c.y + a * std::sin(t), c.x + b * std::cos(t), c.y + b * std::sin(t), 0.8f, true);
	}
}

bool PinwheelView::scopeDrawn(int ring) const {
	return model_.live && model_.rings[static_cast<size_t>(ring)].on;
}

visage::Point PinwheelView::scopePoint(int ring, size_t i) const {
	const visage::Point c = centre();
	const float r = radius();
	const float x = c.x - r + 2.0f * r * static_cast<float>(i) / static_cast<float>(pw::kScopePoints - 1);
	const float v = model_.rings[static_cast<size_t>(ring)].scope[std::min(i, pw::kScopePoints - 1)];
	return { x, c.y + kScopeSpan * r * (0.5f - std::clamp(v, 0.0f, 1.0f)) };
}

double PinwheelView::rungSpeed(int r) const {
	if (!laddered() || r < 0 || r >= static_cast<int>(pw::kStepBeats.size())) {
		return -1.0;
	}
	const double hz = 1.0 / (pw::stepBeatsOf(r) * static_cast<double>(model_.secondsPerBeat));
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
	// THE RINGS' SETTINGS come from the device's fields whatever the engine says: on, petals, each petal by Symmetry.
	const auto own = [&](int k) {
		return k == 0 || fieldOf(pw::rotorParam(k, pw::RField::Clutch)) < 1.0f;
	};
	for (int k = 0; k < pw::kRotors; ++k) {
		Ring& r = model_.rings[static_cast<size_t>(k)];
		const auto f = [&](pw::RField x) { return fieldOf(pw::rotorParam(k, x)); };
		r.on = f(pw::RField::On) >= 0.5f;
		r.own = own(k);
		r.petals = std::clamp(static_cast<int>(std::lround(f(pw::RField::Petals))), pw::kPetalsMin, pw::kPetalsMax);
		r.spread = std::clamp(f(pw::RField::Spread), 0.0f, 1.0f);
		const int zone = std::clamp(static_cast<int>(std::lround(f(pw::RField::SymZone))), 0, static_cast<int>(pw::SymZone::kCount) - 1);
		const pw::RField coord[] = { pw::RField::SymWidth, pw::RField::SymEdge, pw::RField::SymPhase, pw::RField::SymAsym,
			                         pw::RField::SymTwist };
		const pw::Symmetry sym = pw::symmetryOf(zone, f(coord[zone]));
		const double width = pw::petalWidthOf(f(pw::RField::Width));
		const float edge = f(pw::RField::Edge);
		for (int j = 0; j < pw::kPetalsMax; ++j) {
			r.petal[static_cast<size_t>(j)] = pw::petalOf(j, r.petals, width, edge, sym);
		}
		// ITS WEIGHT: its own Mass, or rotor 1's while it is clutched rigidly to it.
		const int by = r.own ? k : 0;
		r.mass = pw::massOf(fieldOf(pw::rotorParam(by, pw::RField::Mass)));
	}
	// THE CROWN's ON IS THE DEVICE's FIELD, readings or none: the fringe shows wherever the crown is on.
	model_.crown.on = fieldOf(pw::Param::CrownOn) >= 0.5f;
	const size_t count = host_.readingCountAt(device_);
	if (count < static_cast<size_t>(pw::Reading::kCount)) {
		model_.live = false;
		model_.crown.hz = 0.0f; // nothing heard without the engine's word
		model_.crown.confidence = 0.0f;
	}
	else {
		const auto reading = [&](size_t i) {
			const float v = host_.readingAt(device_, i);
			return std::isfinite(v) ? v : 0.0f;
		};
		model_.live = true;
		model_.crown.angle = std::clamp(reading(static_cast<size_t>(pw::Reading::CrownAngle)), 0.0f, 1.0f);
		model_.crown.hz = std::max(0.0f, reading(static_cast<size_t>(pw::Reading::PitchHz)));
		model_.crown.confidence = std::clamp(reading(static_cast<size_t>(pw::Reading::PitchConfidence)), 0.0f, 1.0f);
		model_.speed = std::clamp(reading(pw::rotorReading(0, pw::RotorReading::Speed)), 0.0f, static_cast<float>(pw::kMaxSpeed));
		model_.target = std::clamp(reading(pw::rotorReading(0, pw::RotorReading::Target)), -1.0f, 64.0f);
		model_.rung = static_cast<int>(std::lround(std::clamp(reading(pw::rotorReading(0, pw::RotorReading::Rung)), -1.0f, 5.0f)));
		model_.topHz = std::max(1.0e-3f, reading(pw::rotorReading(0, pw::RotorReading::TopHz)));
		model_.secondsPerBeat = std::max(1.0e-3f, reading(static_cast<size_t>(pw::Reading::SecondsPerBeat)));
		for (int k = 0; k < pw::kRotors; ++k) {
			Ring& r = model_.rings[static_cast<size_t>(k)];
			r.angle = std::clamp(reading(pw::rotorReading(k, pw::RotorReading::Angle)), 0.0f, 1.0f);
			r.shape = std::clamp(reading(pw::rotorReading(k, pw::RotorReading::Shape)), 0.0f, 1.0f);
			r.speed = std::clamp(reading(pw::rotorReading(k, pw::RotorReading::Speed)), 0.0f, static_cast<float>(pw::kMaxSpeed));
			for (size_t i = 0; i < pw::kScopePoints; ++i) {
				r.scope[i] = std::clamp(reading(pw::scopeReading(k, i)), 0.0f, 1.0f);
			}
		}
	}
	const auto same = [](const Model& a, const Model& b) {
		if (!(a.crown == b.crown) || a.live != b.live || a.speed != b.speed || a.target != b.target || a.rung != b.rung || a.topHz != b.topHz
		    || a.secondsPerBeat != b.secondsPerBeat) {
			return false;
		}
		for (size_t k = 0; k < a.rings.size(); ++k) {
			const Ring& x = a.rings[k];
			const Ring& y = b.rings[k];
			if (x.on != y.on || x.own != y.own || x.angle != y.angle || x.shape != y.shape || x.speed != y.speed
			    || x.petals != y.petals || x.mass != y.mass || x.scope != y.scope) {
				return false;
			}
			for (size_t j = 0; j < x.petal.size(); ++j) {
				if (x.petal[j].centre != y.petal[j].centre || x.petal[j].width != y.petal[j].width || x.petal[j].edge != y.petal[j].edge
				    || x.petal[j].skew != y.petal[j].skew) {
					return false;
				}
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
	case 0: return "Rotor 1's Width: how much of each petal's share it covers — drag its ring's handle outward for wider";
	case 1: return "Rotor 2's Width: how much of each petal's share it covers — drag its ring's handle outward for wider";
	case 2: return "Rotor 3's Width: how much of each petal's share it covers — drag its ring's handle outward for wider";
	default:
		return "The pinwheel: a ring of petals per rotor, each turning at its rotor's speed, drawn heavier the heavier "
		       "the rotor and brighter while it acts; behind them, faint, each rotor's window over the last bar. The "
		       "centre is rotor 1's speed against Top, with the Governor's target and the Steps ladder. Drag a ring's "
		       "handle for its Width";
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
	// THE PETALS: each a stroke along its outline (`outlineRadius`, the curve that cuts the sound) across its own share of
	// the ring at its own width — a band between two copies of the outline offset either side by half the stroke, the
	// stroke as heavy as its rotor at mid-side and 1 px at the tip and both corners — brighter while it acts.
	const auto at = [&](float rad, float ang) { return visage::Point { c.x + rad * std::cos(ang), c.y + rad * std::sin(ang) }; };
	constexpr size_t kPts = 2 * kOutlineSteps + 1;
	// EACH EAR's PETALS AS ONE BAND, the same weight: the left's at their angles, the right ear's (a Spread) at theirs.
	const auto drawPetals = [&](uint32_t ink, bool rightEar) {
	canvas.setColor(ink);
	for (int j = 0; j < r.petals; ++j) {
		const float t = rightEar ? rightEarAngle(k, j) : petalAngle(k, j);
		const float half = 0.5f * static_cast<float>(r.petal[static_cast<size_t>(j)].width) * kTwoPi / static_cast<float>(r.petals);
		std::array<visage::Point, kPts> pts {};
		std::array<float, kPts> xs {};
		for (size_t i = 0; i < kPts; ++i) {
			const float x = outlineSampleX(static_cast<int>(i));
			xs[i] = x;
			pts[i] = at(outlineRadius(k, j, x), t + x * half);
		}
		std::array<visage::Point, kPts> in {};
		std::array<visage::Point, kPts> out {};
		for (size_t i = 0; i < kPts; ++i) {
			const visage::Point p = pts[i == 0 ? 0 : i - 1];
			const visage::Point q = pts[i + 1 < kPts ? i + 1 : kPts - 1];
			float nx = -(q.y - p.y);
			float ny = q.x - p.x;
			const float len = std::max(1.0e-4f, std::hypot(nx, ny));
			const float w = 0.5f * strokeWidthAt(k, xs[i]);
			nx *= w / len;
			ny *= w / len;
			in[i] = { pts[i].x - nx, pts[i].y - ny };
			out[i] = { pts[i].x + nx, pts[i].y + ny };
		}
		for (size_t i = 0; i + 1 < kPts; ++i) {
			canvas.triangle(in[i].x, in[i].y, out[i].x, out[i].y, out[i + 1].x, out[i + 1].y);
			canvas.triangle(in[i].x, in[i].y, out[i + 1].x, out[i + 1].y, in[i + 1].x, in[i + 1].y);
		}
	}
	};
	(void)hue;
	if (rightEarDrawn(k)) {
		drawPetals(rightEarInk(k), true); // under the left's, in its own shade of the rotor's colour
	}
	drawPetals(petalInk(k), false);
	// A ROTOR WITH ITS OWN LAW HEARD: a tick on its rim for its own speed, on the gauge's scale (rotor 1's is the needle).
	if (r.own && k > 0) {
		const float ang = gaugeAngle(r.speed);
		canvas.setColor(withAlpha(hue, 0.9f));
		canvas.segment(c.x + (b - 3.0f) * std::cos(ang), c.y + (b - 3.0f) * std::sin(ang), c.x + (b + 3.0f) * std::cos(ang),
		               c.y + (b + 3.0f) * std::sin(ang), 1.5f, true);
	}
}

void PinwheelView::drawScope(visage::Canvas& canvas) const {
	// FAINT, BEHIND THE PETALS: each rotor that is on, its window over the last bar in its colour.
	for (int k = 0; k < pw::kRotors; ++k) {
		if (!scopeDrawn(k)) {
			continue;
		}
		canvas.setColor(withAlpha(ringColour(k), kScopeAlpha));
		for (size_t i = 0; i + 1 < pw::kScopePoints; ++i) {
			const visage::Point p = scopePoint(k, i);
			const visage::Point q = scopePoint(k, i + 1);
			canvas.segment(p.x, p.y, q.x, q.y, 1.0f, true);
		}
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
	drawScope(canvas);
	drawLetters(canvas); // faint, behind the petals
	for (int k = 0; k < pw::kRotors; ++k) {
		drawRing(canvas, k);
	}
	drawCrown(canvas);
	drawGauge(canvas);
	// THE HANDLES, last: modulation under and over each, as every plot handle draws it.
	for (int k = 0; k < pw::kRotors; ++k) {
		const visage::Point at = handleCentre(k);
		ModHandle& mod = mods_[static_cast<size_t>(k)];
		mod.drawUnder(canvas, at.x, at.y, kHandleRadius);
		canvas.setColor(withAlpha(ringColour(k), model_.rings[static_cast<size_t>(k)].on ? 1.0f : 0.45f));
		canvas.circle(at.x - kHandleRadius, at.y - kHandleRadius, 2.0f * kHandleRadius);
		mod.drawOver(canvas, at.x, at.y, kHandleRadius);
	}
}

} // namespace feathers::ui
