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

#include "backplane/device_host.h"
#include "device/modulatable.h"
#include "fx/pinwheel/pinwheel_types.h"
#include "plugin/ui/frame_watchers.h"
#include "plugin/ui/mod_handle.h"
#include "plugin/ui/mod_state.h"
#include "plugin/ui/tooltip.h"

#include <visage/ui.h>

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <vector>

// THE PINWHEEL — Pinwheel's hero, on its card and in its window alike: an abstract line-art flower, face on, centred, no
// stem, drawn from the engine's readings (`pinwheel::Reading`). It is square: it draws in the largest square its frame
// holds, centred.
//
//          ╭───╮                 THE RINGS: one per rotor, rotor 1 innermost, each in its own colour (`kSpin1..3`), its
//       ╭─(  ◆  )─╮              petals at its own turn, each at its own centre, width and Edge (`petalOf`, Symmetry:
//      (  ╭─────╮  )             the very values that cut the sound). A petal is a stroke, not a fill: a band between
//      ( (  ╰▲╯  ) )             two copies of its outline, as wide as its rotor is heavy at mid-side and tapering to
//       ╰─(     )─╯              1 px at its tip and both base corners, brighter while it acts. A ring that is off is a
//          ╰───╯                 faint dotted circle; a rotor with its own law heard carries a tick for its own speed.
//                                THE GAUGE, in the centre: rotor 1's speed as an arc (Top / 64 .. 1.25 Top, log), the
//                                needle its speed, Top a tick, the Governor's target a diamond, and with Steps the
//                                ladder's rungs as ticks, the held one lit.
//                                THE SCOPE, faint behind the petals: each rotor's window over the last bar (the readings'
//                                peak-decimated history), in its colour; an off rotor draws none.
//
// Each ring is its Width's handle: a one-axis `ModHandle` at the ring's top, dragged radially (outward is wider), armed
// it routes a source, right-clicked on a route it opens the sources menu — Bubbles' Size handle's pattern.

namespace feathers::ui {

class PinwheelView final : public visage::Frame, public TooltipSource {
public:
	PinwheelView(const backplane::DeviceHost& host, DeviceInstanceId device,
	             std::array<device::Modulatable*, fx::pinwheel::kRotors> widths);

	/// READ THE READINGS: true when what is drawn changed.
	bool refresh();
	void refreshWatch();
	void draw(visage::Canvas& canvas) override;
	[[nodiscard]] const char* tooltipAt(visage::Point local) const override;
	void offeredControls(std::vector<Offered>& out) const override;
	[[nodiscard]] ModHandlePlan modPlanOf(int ring) const { return mods_[static_cast<size_t>(ring)].plan(); }

	static constexpr float kHandleRadius = 4.5f;
	static constexpr float kGaugeTop = 1.25f;    ///< the gauge's far end, in Top's
	static constexpr float kGaugeOctaves = 6.0f; ///< from Top / 64
	static constexpr float kGaugeStart = 2.35619449f; ///< 135 degrees: the arc runs clockwise from here
	static constexpr float kGaugeSweep = 4.71238898f; ///< 270 degrees
	/// THE STROKE: 1 px at its lightest; at mid-side kMaxStroke px for the heaviest Mass, by log Mass between.
	static constexpr float kMinStroke = 1.0f;
	static constexpr float kMaxStroke = 6.0f;
	/// THE SCOPE: how faint, and the share of the flower's height its traces swing over.
	static constexpr float kScopeAlpha = 0.22f;
	static constexpr float kScopeSpan = 0.5f;

	struct Ring {
		bool on = false;
		bool own = false;   ///< its own law heard (rotor 1; rotors 2 and 3 below Clutch 100%): its own speed's tick
		float angle = 0.0f; ///< 0..1 of a turn
		float shape = 0.0f; ///< its petal window now
		float speed = 0.0f; ///< its rotor's, in its Top's
		int petals = 1;
		float spread = 0.0f; ///< the right ear's petals this share of a petal on (its Spread)
		double mass = 0.5; ///< its weight, seconds: its own Mass, or rotor 1's while clutched rigidly to it
		std::array<fx::pinwheel::Petal, fx::pinwheel::kPetalsMax> petal {}; ///< each petal's centre, width, Edge
		std::array<float, fx::pinwheel::kScopePoints> scope {};              ///< its window over the last bar, oldest first
	};
	/// THE CROWN, read from the readings: on, its turn, the pitch heard and how clear it is.
	struct Crown {
		bool on = false;
		float angle = 0.0f;
		float hz = 0.0f;
		float confidence = 0.0f;
		friend bool operator==(const Crown&, const Crown&) = default;
	};
	struct Model {
		Crown crown {};
		bool live = false;
		float speed = 0.0f;
		float target = -1.0f;
		int rung = -1;
		float topHz = 8.0f;
		float secondsPerBeat = 0.5f;
		std::array<Ring, fx::pinwheel::kRotors> rings {};
	};
	[[nodiscard]] const Model& modelForTest() const { return model_; }

	//-- geometry, in the view's own coordinates, shared by the drawing, the hit tests and the cases ------------//
	[[nodiscard]] visage::Point centre() const;
	[[nodiscard]] float radius() const;         ///< the flower's outer edge
	[[nodiscard]] float gaugeRadius() const;    ///< the centre gauge's arc
	[[nodiscard]] float ringInner(int ring) const;
	[[nodiscard]] float ringOuter(int ring) const;
	/// WHERE A WIDTH (0..1, the control's value) PUTS ITS RING's HANDLE, radially, and back.
	[[nodiscard]] float handleRadius(int ring, double width) const;
	[[nodiscard]] double widthAtRadius(int ring, float r) const;
	[[nodiscard]] visage::Point handleCentre(int ring) const;
	[[nodiscard]] int handleAt(visage::Point p) const;
	/// THE RING A POINT IS ON (between its inner and outer edge), or -1.
	[[nodiscard]] int ringAt(visage::Point p) const;
	/// THE RIGHT EAR's PETALS, a second outline in `rightEarColour`: drawn only for a ring that is on with Spread above 0, each
	/// petal at its own angle less 2 pi x Spread / Petals (the right ear meets a petal Spread x a petal sooner in the turn).
	[[nodiscard]] bool rightEarDrawn(int ring) const;
	[[nodiscard]] float rightEarAngle(int ring, int petal) const;
	/// WHAT A PRESS ON A RING (not on its width handle) does: the card shows that rotor's tab.
	void setOnRingPressed(std::function<void(int)> pressed) { onRingPressed_ = std::move(pressed); }
	/// A SPEED (in Top's) ON THE GAUGE's SCALE, 0..1 of its sweep; 0 for the left end and below.
	[[nodiscard]] static double gaugeU(double speed);
	[[nodiscard]] static float gaugeAngle(double speed);
	/// PETAL j OF RING k's CENTRE ANGLE, radians (0 at the right, clockwise on screen): its rotor's turn plus its own
	/// centre (`petalOf`, Symmetry's Phase), a quarter turn back so the first petal's even place is at the top.
	[[nodiscard]] float petalAngle(int ring, int petal) const;
	/// HOW BRIGHT RING k's PETALS ARE DRAWN, 0..1: dim at rest, full while acting.
	[[nodiscard]] float ringBrightness(int ring) const;
	/// RING k's PETAL j's OUTLINE at x across it (-1 .. 1, 0 its centre line): the radius it is drawn at — the inner
	/// edge plus `petalOutlineOf(1 - |x|)` at the petal's own Edge, the very curve that cuts the sound.
	[[nodiscard]] float outlineRadius(int ring, int petal, float x) const;
	/// THE STROKE's WIDTH, px, at x across a petal of ring k: kMinStroke at the tip (0) and both base corners (+-1),
	/// `strokeOf` the ring's Mass at mid-side (+-1/2), sin(pi |x|) between.
	[[nodiscard]] float strokeWidthAt(int ring, float x) const;
	/// RING k's FULL STROKE (mid-side), px: kMinStroke at the lightest Mass, kMaxStroke at the heaviest, by log Mass.
	[[nodiscard]] float strokeOf(int ring) const;
	static constexpr int kOutlineSteps = 16;
	/// WHERE THE DRAWN OUTLINE's SAMPLE i (0 .. 2 kOutlineSteps) SITS ACROSS THE PETAL, x in -1 .. 1: cubic, denser toward
	/// the corners, so a square's near-vertical sides are drawn as sides. The stroke's taper (`strokeWidthAt`) reads x,
	/// so at a square the band is 1 px up the sides and at the top corners, heaviest across the middle of the top.
	[[nodiscard]] static float outlineSampleX(int i);
	/// WHETHER RING k's SCOPE IS DRAWN (its rotor on), and its point i, in the view's coordinates: left to right
	/// across the flower, oldest first, high while a petal acts.
	[[nodiscard]] bool scopeDrawn(int ring) const;
	[[nodiscard]] visage::Point scopePoint(int ring, size_t i) const;
	/// THE CROWN's FRINGE: drawn whenever the crown is on (hidden only when it is off), in a band of its own between the
	/// gauge and rotor 1's ring (`crownBand`); faint at kCrownMinBrightness while nothing is heard, brightening with the
	/// ear's confidence (after its Hold); its petals as dense as the pitch heard is high (pitch / kCrownHzPerPetal,
	/// kCrownPetalsMin .. kCrownPetalsMax), kCrownPetalsMin before any is.
	[[nodiscard]] bool crownDrawn() const;
	[[nodiscard]] int crownPetals() const;
	[[nodiscard]] float crownBrightness() const;
	[[nodiscard]] float crownInner() const;
	[[nodiscard]] float crownOuter() const;
	static constexpr float kCrownHzPerPetal = 10.0f;
	static constexpr int kCrownPetalsMin = 12;
	static constexpr int kCrownPetalsMax = 96;
	static constexpr float kCrownMinBrightness = 0.2f;
	/// THE CROWN's BAND, px: a share of the flower's radius, never under kCrownBandMin (the card's 124 px flower).
	[[nodiscard]] float crownBand() const;
	static constexpr float kCrownBandShare = 0.08f;
	static constexpr float kCrownBandMin = 4.0f;
	[[nodiscard]] static uint32_t crownColour();
	/// THE CROWN's LETTERS — the 50 of the Sanskrit alphabet (16 vowels, 34 consonants; Om is not among them), faint in
	/// the background round the flower's edge, fading in with the ear's confidence (after its Hold); the letter at the
	/// heard pitch class's place round the ring (C at the top, clockwise) glows a little more. Hidden while the crown is
	/// off. Drawn in the subset of Noto Sans Devanagari the editor embeds (`resources::fonts`).
	static constexpr int kCrownLetters = 50;
	[[nodiscard]] static const std::array<const char*, kCrownLetters>& crownLetters();
	static constexpr float kLetterAlpha = 0.12f;
	static constexpr float kGlowAlpha = 0.3f;
	[[nodiscard]] bool lettersDrawn() const;
	[[nodiscard]] float letterAlpha(int i) const;
	[[nodiscard]] int glowLetter() const; ///< -1 while no pitch is heard
	[[nodiscard]] float letterSize() const;
	[[nodiscard]] float letterRingRadius() const;
	[[nodiscard]] visage::Point letterCentre(int i) const;
	/// THE EMBEDDED FONT's BYTES, for a case to read its cmap.
	[[nodiscard]] static std::span<const unsigned char> crownFontForTest();
	[[nodiscard]] double rungSpeed(int r) const;
	[[nodiscard]] bool laddered() const { return model_.live && model_.rung >= 0; }
	[[nodiscard]] static uint32_t ringColour(int ring);
	/// **THE RIGHT EAR's COLOUR, ONE SOURCE** for the card and the window: the rotor's own colour turned kRightEarHueShift
	/// degrees round the hue wheel (saturation and value kept), near enough to read as its rotor, far enough to tell apart.
	static constexpr float kRightEarHueShift = 18.0f;
	[[nodiscard]] static uint32_t rightEarColour(int ring);
	/// WHAT `draw` PAINTS THE RIGHT EAR's PETALS WITH: its colour at the left's brightness (lit while it acts, as the left).
	[[nodiscard]] uint32_t rightEarInk(int ring) const;
	/// WHAT `draw` PAINTS THE LEFT's WITH.
	[[nodiscard]] uint32_t petalInk(int ring) const;

private:
	[[nodiscard]] float fieldOf(fx::pinwheel::Param p) const;
	void drawScope(visage::Canvas& canvas) const;
	void drawRing(visage::Canvas& canvas, int ring) const;
	void drawGauge(visage::Canvas& canvas) const;
	void drawCrown(visage::Canvas& canvas) const;
	void drawLetters(visage::Canvas& canvas);
	std::unique_ptr<visage::Font> letterFont_;
	float letterFontSize_ = 0.0f;

	const backplane::DeviceHost& host_;
	DeviceInstanceId device_;
	std::array<device::Modulatable*, fx::pinwheel::kRotors> widths_ {};
	std::array<ModHandle, fx::pinwheel::kRotors> mods_ {};
	Model model_ {};
	bool reducedMotion_ = false;
	int dragging_ = -1;
	std::function<void(int)> onRingPressed_;
	bool gestureOpen_ = false;
	int hovering_ = -1;
	ModState* watched_ = nullptr;
	Watch watch_ {};
};

} // namespace feathers::ui
