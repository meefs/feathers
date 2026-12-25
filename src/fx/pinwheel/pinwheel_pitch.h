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


#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

// THE CROWN's EAR — a pitch follower on the input, the YIN difference function over a decimated copy of the sound
// (de Cheveigné and Kawahara's cumulative-mean-normalised difference), self-contained and allocation-free.
//
//   The sound is lowpassed (two Butterworth biquads at kPitchAntiAlias of the decimated Nyquist) and kept every
//   `decimation()`-th sample, so the search runs near kPitchRate. Every kPitchHop decimated samples, over the last
//   kPitchWindow of them, d(tau) = sum (x_j - x_{j+tau})^2 for tau from rate / kPitchMaxHz to rate / kPitchMinHz, and
//   d'(tau) = d(tau) x tau / sum_{1..tau} d. The first tau where d' dips under kPitchThreshold (at its local minimum),
//   refined by a parabola through its neighbours, is the period; pitch = rate / tau.
//   CONFIDENCE is 1 - d' there, while it is clear (under the threshold, and the sound above kPitchFloor); else 0. It is
//   smoothed over kPitchConfidenceSeconds, so with no clear pitch the crown fades rather than jumps, and the pitch holds
//   its last clear value.

namespace feathers::fx::pinwheel {

inline constexpr double kPitchRate = 12000.0;
inline constexpr int kPitchWindow = 512;
inline constexpr int kPitchHop = 128;
inline constexpr double kPitchMinHz = 50.0;
inline constexpr double kPitchMaxHz = 1000.0;
inline constexpr double kPitchThreshold = 0.2;
inline constexpr double kPitchFloor = 1.0e-4; ///< the window's RMS under which nothing is heard
inline constexpr double kPitchConfidenceSeconds = 0.03;
inline constexpr double kPitchAntiAlias = 0.8;
inline constexpr int kPitchMaxLag = 512; ///< the longest lag any rate up to 96 kHz decimates to (rate / kPitchMinHz)
inline constexpr int kPitchLine = 2048; ///< a power of two at least kPitchWindow + kPitchMaxLag

class PitchFollower {
public:
	void prepare(double sampleRate) noexcept {
		sampleRate_ = sampleRate > 0.0 ? sampleRate : 48000.0;
		decimation_ = std::max(1, static_cast<int>(std::lround(sampleRate_ / kPitchRate)));
		rate_ = sampleRate_ / decimation_;
		minLag_ = std::max(2, static_cast<int>(std::floor(rate_ / kPitchMaxHz)));
		maxLag_ = std::min(kPitchMaxLag - 2, static_cast<int>(std::ceil(rate_ / kPitchMinHz)));
		// THE ANTI-ALIAS: a Butterworth lowpass (RBJ, Q = 1/sqrt 2) at kPitchAntiAlias of the decimated Nyquist, twice.
		const double fc = kPitchAntiAlias * 0.5 * rate_;
		const double w = 2.0 * 3.14159265358979323846 * fc / sampleRate_;
		const double alpha = std::sin(w) / (2.0 * 0.7071067811865476);
		const double cw = std::cos(w);
		const double a0 = 1.0 + alpha;
		b0_ = (1.0 - cw) * 0.5 / a0;
		b1_ = (1.0 - cw) / a0;
		b2_ = b0_;
		a1_ = -2.0 * cw / a0;
		a2_ = (1.0 - alpha) / a0;
		confidenceStep_ = 1.0 - std::exp(-(static_cast<double>(kPitchHop) / rate_) / kPitchConfidenceSeconds);
		reset();
	}
	void reset() noexcept {
		line_.fill(0.0f);
		biquad_ = {};
		at_ = 0;
		phase_ = 0;
		sinceHop_ = 0;
		filled_ = 0;
		hz_ = 0.0;
		confidence_ = 0.0;
		rawConfidence_ = 0.0;
	}
	/// ONE SAMPLE OF THE SOUND (mono).
	void push(double x) noexcept {
		for (Biquad& b : biquad_) {
			const double y = b0_ * x + b1_ * b.x1 + b2_ * b.x2 - a1_ * b.y1 - a2_ * b.y2;
			b.x2 = b.x1;
			b.x1 = x;
			b.y2 = b.y1;
			b.y1 = std::fabs(y) < 1.0e-30 ? 0.0 : y;
			x = b.y1;
		}
		if (++phase_ < decimation_) {
			return;
		}
		phase_ = 0;
		line_[static_cast<size_t>(at_)] = static_cast<float>(x);
		at_ = (at_ + 1) & (kPitchLine - 1);
		filled_ = std::min(filled_ + 1, kPitchLine);
		if (++sinceHop_ >= kPitchHop) {
			sinceHop_ = 0;
			analyse();
		}
	}
	[[nodiscard]] double hz() const noexcept { return hz_; }
	[[nodiscard]] double confidence() const noexcept { return confidence_; }
	[[nodiscard]] double rawConfidenceForTest() const noexcept { return rawConfidence_; }
	[[nodiscard]] int decimation() const noexcept { return decimation_; }
	[[nodiscard]] double rate() const noexcept { return rate_; }

private:
	struct Biquad {
		double x1 = 0.0, x2 = 0.0, y1 = 0.0, y2 = 0.0;
	};
	[[nodiscard]] float sampleAt(int back) const noexcept { // back = 0 the newest
		return line_[static_cast<size_t>((at_ - 1 - back) & (kPitchLine - 1))];
	}
	void analyse() noexcept {
		if (filled_ < kPitchWindow + maxLag_ + 1) {
			return;
		}
		// THE WINDOW: the kPitchWindow samples ending maxLag_ back, so every lag reads samples that are there.
		const int start = kPitchWindow + maxLag_; // back index of the window's first sample
		double energy = 0.0;
		for (int j = 0; j < kPitchWindow; ++j) {
			const double v = sampleAt(start - j);
			energy += v * v;
		}
		double clear = 0.0;
		if (std::sqrt(energy / kPitchWindow) > kPitchFloor) {
			double running = 0.0;
			int found = -1;
			double bestValue = 1.0e30;
			int best = -1;
			std::array<double, kPitchMaxLag> dn {};
			for (int tau = 1; tau <= maxLag_ + 1; ++tau) {
				double d = 0.0;
				for (int j = 0; j < kPitchWindow; ++j) {
					const double e = static_cast<double>(sampleAt(start - j)) - static_cast<double>(sampleAt(start - j - tau));
					d += e * e;
				}
				running += d;
				dn[static_cast<size_t>(tau)] = running > 0.0 ? d * tau / running : 1.0;
			}
			for (int tau = minLag_; tau <= maxLag_; ++tau) {
				const double v = dn[static_cast<size_t>(tau)];
				if (v < bestValue) {
					bestValue = v;
					best = tau;
				}
				if (v < kPitchThreshold) {
					// THE FIRST DIP UNDER THE THRESHOLD, followed down to its local minimum.
					int t = tau;
					while (t + 1 <= maxLag_ && dn[static_cast<size_t>(t + 1)] < dn[static_cast<size_t>(t)]) {
						++t;
					}
					found = t;
					break;
				}
			}
			const int tau = found >= 0 ? found : best;
			if (tau > minLag_ && tau < maxLag_) {
				const double y0 = dn[static_cast<size_t>(tau - 1)];
				const double y1 = dn[static_cast<size_t>(tau)];
				const double y2 = dn[static_cast<size_t>(tau + 1)];
				const double den = y0 - 2.0 * y1 + y2;
				const double shift = den != 0.0 ? 0.5 * (y0 - y2) / den : 0.0;
				const double period = static_cast<double>(tau) + std::clamp(shift, -0.5, 0.5);
				if (found >= 0) {
					hz_ = rate_ / period;
					clear = std::clamp(1.0 - y1, 0.0, 1.0);
				}
			}
		}
		rawConfidence_ = clear;
		confidence_ += confidenceStep_ * (clear - confidence_);
		confidence_ = confidence_ < 1.0e-9 ? 0.0 : confidence_;
	}

	double sampleRate_ = 48000.0;
	double rate_ = kPitchRate;
	int decimation_ = 4;
	int minLag_ = 12;
	int maxLag_ = 240;
	double b0_ = 1.0, b1_ = 0.0, b2_ = 0.0, a1_ = 0.0, a2_ = 0.0;
	std::array<Biquad, 2> biquad_ {};
	std::array<float, kPitchLine> line_ {};
	int at_ = 0;
	int phase_ = 0;
	int sinceHop_ = 0;
	int filled_ = 0;
	double hz_ = 0.0;
	double confidence_ = 0.0;
	double rawConfidence_ = 0.0;
	double confidenceStep_ = 0.1;
};

} // namespace feathers::fx::pinwheel
