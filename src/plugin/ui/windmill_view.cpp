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


#include "plugin/ui/windmill_view.h"

#include "plugin/ui/celestial.h" // reducedMotionRequested
#include "plugin/ui/theme.h"

#include <algorithm>
#include <cmath>

namespace feathers::ui {

namespace wml = fx::windmill;

namespace {

constexpr float kTwoPi = 6.2831853f;
/// THE STREAKS' ROWS AND DASH LENGTHS, fixed: a streak's place is its index's, so the picture is the same every open.
float streakRow(int i) {
	const float g = 0.6180339887f * static_cast<float>(i + 1);
	return g - std::floor(g);
}
/// THE WARM WOOD OF THE TOWER AND THE SAILS' CLOTH.
constexpr uint32_t kWood = 0xffB08A5C;
constexpr uint32_t kCloth = 0xffE9DCC0;

} // namespace

WindmillView::WindmillView(const backplane::DeviceHost& host, DeviceInstanceId device) : host_(host), device_(device) {
	reducedMotion_ = reducedMotionRequested();
	for (int i = 0; i < kStreaks; ++i) {
		const float g = 0.7548776662f * static_cast<float>(i + 1);
		streakX_[static_cast<size_t>(i)] = g - std::floor(g);
	}
}

bool WindmillView::refresh() {
	const size_t count = host_.readingCountAt(device_);
	if (count < static_cast<size_t>(wml::Reading::kCount)) {
		const bool had = model_.live;
		model_ = {};
		return had;
	}
	const auto reading = [&](wml::Reading r) {
		const float v = host_.readingAt(device_, static_cast<size_t>(r));
		return std::isfinite(v) ? v : 0.0f;
	};
	const Model was = model_;
	model_.live = true;
	model_.turn = std::clamp(reading(wml::Reading::Turn), 0.0f, 1.0f);
	model_.speed = std::clamp(reading(wml::Reading::Speed), 0.0f, static_cast<float>(wml::kMaxSpeed));
	model_.target = std::clamp(reading(wml::Reading::Target), -1.0f, static_cast<float>(wml::kMaxSpeed) * 8.0f);
	model_.wind = std::clamp(reading(wml::Reading::Wind), 0.0f, 4.0f);
	model_.rung = static_cast<int>(std::lround(std::clamp(reading(wml::Reading::Rung), -1.0f, 5.0f)));
	model_.sails = std::clamp(static_cast<int>(std::lround(reading(wml::Reading::Sails))), wml::kSailsMin, wml::kSailsMax);
	model_.open = std::clamp(reading(wml::Reading::Open), 0.0f, 1.0f);
	model_.topHz = std::max(1.0e-3f, reading(wml::Reading::TopHz));
	model_.passHz = std::max(0.0f, reading(wml::Reading::PassHz));
	model_.secondsPerBeat = std::max(1.0e-3f, reading(wml::Reading::SecondsPerBeat));
	// THE WIND BLOWS THE STREAKS ON, as fast as it is (they stand still with the motion reduced).
	bool moved = false;
	if (!reducedMotion_ && model_.wind > 0.0f) {
		const float step = 0.01f + 0.03f * std::min(model_.wind, 1.5f);
		for (float& x : streakX_) {
			x += step;
			x -= std::floor(x);
		}
		moved = true;
	}
	++refreshes_;
	const auto same = [](const Model& a, const Model& b) {
		return a.live == b.live && a.turn == b.turn && a.speed == b.speed && a.target == b.target && a.wind == b.wind
		       && a.rung == b.rung && a.sails == b.sails && a.open == b.open && a.topHz == b.topHz && a.passHz == b.passHz
		       && a.secondsPerBeat == b.secondsPerBeat;
	};
	return moved || !same(was, model_);
}

const char* WindmillView::tooltipAt(visage::Point) const {
	return "The windmill: its sails at the engine's own angle, darker while they cover the sound, and the wind blowing on "
	       "them. The gauge is the speed against Top, with the Governor's target and, with Steps, the ladder's rungs";
}

visage::Point WindmillView::hub() const {
	const float h = std::max(0.0f, height() - kGaugeHeight);
	return { 0.55f * width(), 0.48f * h };
}

float WindmillView::sailLength() const {
	const float h = std::max(0.0f, height() - kGaugeHeight);
	return std::max(4.0f, std::min(0.42f * h, 0.3f * width()));
}

float WindmillView::gaugeLeft() const { return 12.0f; }
float WindmillView::gaugeRight() const { return std::max(gaugeLeft() + 1.0f, width() - 28.0f); }
float WindmillView::gaugeY() const { return height() - kGaugeHeight + 8.0f; }

float WindmillView::gaugeX(double speed) const {
	// LOG: Top / 2^kGaugeOctaves at the left end, kGaugeTop x Top at the right; slower than the left end sits on it.
	const double lo = std::exp2(-static_cast<double>(kGaugeOctaves));
	const double span = std::log2(static_cast<double>(kGaugeTop) / lo);
	const double u = speed <= lo ? 0.0 : std::clamp(std::log2(speed / lo) / span, 0.0, 1.0);
	return gaugeLeft() + static_cast<float>(u) * (gaugeRight() - gaugeLeft());
}

float WindmillView::sailAngle(int sail) const {
	const float turn = reducedMotion_ ? 0.0f : model_.turn;
	return kTwoPi * (turn + static_cast<float>(sail) / static_cast<float>(model_.sails));
}

int WindmillView::streakCount() const {
	if (!model_.live || model_.wind <= 0.0f) {
		return 0;
	}
	return std::clamp(static_cast<int>(std::lround(2.0f + 12.0f * std::min(model_.wind, 1.25f))), 1, kStreaks);
}

bool WindmillView::blurred() const {
	return !reducedMotion_ && model_.passHz > kBlurPassHz;
}

bool WindmillView::triplet() const {
	return host_.fieldAt(device_, static_cast<size_t>(wml::Param::Triplet)) >= 0.5f;
}

bool WindmillView::laddered() const {
	return model_.live && model_.rung >= 0;
}

double WindmillView::rungSpeed(int r) const {
	if (!laddered() || r < 0 || r >= static_cast<int>(wml::kStepBeats.size())) {
		return -1.0;
	}
	const double hz = 1.0 / (wml::stepBeatsOf(r, triplet()) * static_cast<double>(model_.secondsPerBeat));
	if (hz > static_cast<double>(model_.topHz) * (1.0 + 1.0e-6)) {
		return -1.0; // past Top: not a rung the ladder climbs to
	}
	return hz / static_cast<double>(model_.topHz);
}

void WindmillView::draw(visage::Canvas& canvas) {
	canvas.setColor(withAlpha(kLine, 0.35f));
	canvas.roundedRectangleBorder(0.0f, 0.0f, width(), height(), 4.0f, 1.0f);
	drawWind(canvas);
	drawMill(canvas);
	drawGauge(canvas);
}

void WindmillView::drawWind(visage::Canvas& canvas) const {
	const int n = streakCount();
	const float h = std::max(0.0f, height() - kGaugeHeight);
	const float dash = 10.0f + 8.0f * std::min(model_.wind, 1.25f);
	for (int i = 0; i < n; ++i) {
		const float y = 6.0f + streakRow(i) * std::max(0.0f, h - 12.0f);
		const float x = streakX_[static_cast<size_t>(i)] * (width() + dash) - dash;
		canvas.setColor(withAlpha(kMuted, 0.35f + 0.25f * streakRow(i + 7)));
		canvas.segment(std::max(2.0f, x), y, std::clamp(x + dash, 2.0f, width() - 2.0f), y, 1.0f, true);
	}
}

void WindmillView::drawMill(visage::Canvas& canvas) const {
	const visage::Point c = hub();
	const float len = sailLength();
	const float baseY = std::max(c.y, height() - kGaugeHeight - 2.0f);
	// THE TOWER: a tapering body from under the hub to the ground.
	canvas.setColor(withAlpha(kWood, 0.55f));
	const float topHalf = 0.10f * len;
	const float footHalf = 0.22f * len;
	canvas.triangle(c.x - topHalf, c.y, c.x + topHalf, c.y, c.x + footHalf, baseY);
	canvas.triangle(c.x - topHalf, c.y, c.x + footHalf, baseY, c.x - footHalf, baseY);
	canvas.setColor(withAlpha(kWood, 0.9f));
	canvas.segment(c.x - footHalf - 6.0f, baseY, c.x + footHalf + 6.0f, baseY, 1.0f, true);

	if (blurred()) {
		// SPUN PAST THE EYE: a disc, as covered as the sails are on average.
		canvas.setColor(withAlpha(kCloth, 0.18f));
		canvas.circle(c.x - len, c.y - len, 2.0f * len);
		canvas.setColor(withAlpha(kCloth, 0.5f));
		canvas.ring(c.x - len, c.y - len, 2.0f * len, 1.0f);
	}
	else {
		// THE SAILS: a spar from the hub and a lattice sail along its outer part, darker while it covers the sound.
		const float shade = 1.0f - model_.open;
		for (int i = 0; i < model_.sails; ++i) {
			const float a = sailAngle(i);
			const float dx = std::cos(a);
			const float dy = std::sin(a);
			const float px = -dy;
			const float py = dx;
			const float w = 0.16f * len;
			const float in = 0.22f * len;
			canvas.setColor(withAlpha(kWood, 0.95f));
			canvas.segment(c.x, c.y, c.x + dx * len, c.y + dy * len, 1.5f, true);
			const float ax = c.x + dx * in;
			const float ay = c.y + dy * in;
			const float bx = c.x + dx * len;
			const float by = c.y + dy * len;
			canvas.setColor(withAlpha(kCloth, 0.22f + 0.6f * shade));
			canvas.triangle(ax, ay, bx, by, bx + px * w, by + py * w);
			canvas.triangle(ax, ay, bx + px * w, by + py * w, ax + px * w, ay + py * w);
			canvas.setColor(withAlpha(kCloth, 0.75f));
			canvas.segment(ax + px * w, ay + py * w, bx + px * w, by + py * w, 1.0f, true);
			for (int k = 1; k <= 3; ++k) {
				const float t = static_cast<float>(k) / 4.0f;
				const float sx = ax + (bx - ax) * t;
				const float sy = ay + (by - ay) * t;
				canvas.segment(sx, sy, sx + px * w, sy + py * w, 0.8f, true);
			}
		}
	}
	canvas.setColor(withAlpha(kWood, 1.0f));
	canvas.circle(c.x - 3.0f, c.y - 3.0f, 6.0f);
}

void WindmillView::drawGauge(visage::Canvas& canvas) const {
	const float y = gaugeY();
	const float x0 = gaugeLeft();
	const float x1 = gaugeRight();
	canvas.setColor(withAlpha(kLine, 0.9f));
	canvas.segment(x0, y, x1, y, 1.0f, true);
	const visage::Font label = font(kKnobLabelSize);
	// TOP: the free law's full wind.
	const float topX = gaugeX(1.0);
	canvas.setColor(kMuted);
	canvas.segment(topX, y - 4.0f, topX, y + 4.0f, 1.0f, true);
	canvas.text("Top", label, visage::Font::kLeft, x1 + 3.0f, y - 5.0f, 26.0f, 10.0f);
	// THE LADDER, with Steps: a tick a rung under Top, the held one lit and named.
	if (laddered()) {
		for (int r = 0; r < static_cast<int>(wml::kStepBeats.size()); ++r) {
			const double s = rungSpeed(r);
			if (s < 0.0) {
				continue;
			}
			const float x = gaugeX(s);
			const bool held = r == model_.rung;
			canvas.setColor(held ? kAccent : withAlpha(kMuted, 0.8f));
			canvas.segment(x, y, x, y + 5.0f, held ? 1.5f : 1.0f, true);
			if (held) {
				canvas.text(wml::kStepNames[static_cast<size_t>(r)], label, visage::Font::kCenter, x - 16.0f, y + 6.0f, 32.0f,
				            10.0f);
			}
		}
	}
	// THE GOVERNOR's TARGET: a diamond.
	if (model_.live && model_.target >= 0.0f) {
		const float x = gaugeX(model_.target);
		canvas.setColor(kAccent);
		canvas.segment(x, y - 4.0f, x + 4.0f, y, 1.0f, true);
		canvas.segment(x + 4.0f, y, x, y + 4.0f, 1.0f, true);
		canvas.segment(x, y + 4.0f, x - 4.0f, y, 1.0f, true);
		canvas.segment(x - 4.0f, y, x, y - 4.0f, 1.0f, true);
	}
	// THE SPEED: a needle.
	if (model_.live) {
		const float x = gaugeX(model_.speed);
		canvas.setColor(kValue);
		canvas.triangle(x, y - 1.0f, x - 4.0f, y - 8.0f, x + 4.0f, y - 8.0f);
	}
}

} // namespace feathers::ui
